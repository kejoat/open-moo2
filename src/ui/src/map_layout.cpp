// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/map_layout.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <memory>
#include <optional>
#include <utility>

#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {
namespace {

// Rows of the frame picture: the rail above the map window, the button bar below it.
constexpr std::int32_t kMapTopRow = 22;
constexpr std::int32_t kBarTopRow = 422;
constexpr std::int32_t kPanelColumn = 527;  // the right panel starts here

// The top rail is plain on both sides of its centre ornament.
constexpr std::int32_t kRailCutLeft = 140;
constexpr std::int32_t kRailCutRight = 460;
// The ornament hangs two rows into the map window; they go with it (#2420).
constexpr std::int32_t kOrnamentEnd = 24;

// The six buttons of the bar. Rows with lettering are cut left and right of it, where the plate is plain in every row;
// all other rows once, at a place of the ribbed part that continues well with the kRibTile columns before it. The
// columns were chosen by comparing columns of the picture as the screen shows it.
struct ButtonCut {
    std::int32_t plate_left;
    std::int32_t plate_right;
    std::int32_t ribs;
};
constexpr std::array<ButtonCut, 6> kButtons = {
    {{17, 80, 53}, {91, 155, 123}, {172, 225, 207}, {315, 378, 355}, {394, 449, 430}, {478, 517, 502}}};
constexpr std::int32_t kRibTile = 14;  // three ribs
constexpr std::int32_t kLetterTop = 442;
constexpr std::int32_t kLetterBottom = 451;
// A pressed button of the bar has sunk: its lettering stands lower, and above it a row of lamps shines.
constexpr std::int32_t kPressedLetterTop = 448;
constexpr std::int32_t kPressedLetterBottom = 460;
constexpr std::int32_t kLampTop = 444;
constexpr std::int32_t kLampTile = 19;  // from lamp to lamp

// Additional columns of button k: the three left of ZOOM share one half of the extra width, the three right of it the
// other half, so ZOOM stays under the ornament of the top rail.
std::int32_t button_growth(std::int32_t extra, std::size_t k) noexcept {
    const std::int32_t half = extra / 2;
    const auto i = static_cast<std::int32_t>(k % 3);
    return half * (i + 1) / 3 - half * i / 3;
}

// Columns added into one row of the frame picture.
struct Insert {
    std::int32_t at = 0;     // the new columns come before this one
    std::int32_t count = 0;  // how many
    std::int32_t tile = 1;   // filled with this many columns left of `at`, repeated; 0 = nothing (transparent)
};

// Where the wide map screen takes new columns, by row; `pressed`: the button of the bar that is down in the picture.
std::vector<Insert> inserts(std::int32_t extra, std::int32_t y, std::optional<std::size_t> pressed) {
    if (y < kOrnamentEnd) {
        const std::int32_t tile = y < kMapTopRow ? 1 : 0;  // beside the ornament's last rows is the map
        return {{kRailCutLeft, extra / 2, tile}, {kRailCutRight, extra - extra / 2, tile}};
    }
    if (y < kBarTopRow) {
        return {{kPanelColumn, extra, 0}};
    }
    std::vector<Insert> out;
    for (std::size_t k = 0; k < kButtons.size(); ++k) {
        const std::int32_t n = button_growth(extra, k);
        const ButtonCut& b = kButtons.at(k);
        const bool down = pressed == k;
        const bool letters =
            down ? y >= kPressedLetterTop && y <= kPressedLetterBottom : y >= kLetterTop && y <= kLetterBottom;
        const bool lamps = down && y >= kLampTop && y < kPressedLetterTop;
        if (letters) {
            out.push_back({b.plate_left, n / 2, 1});
            out.push_back({b.plate_right, n - n / 2, 1});
        } else {
            out.push_back({b.ribs, n, lamps ? kLampTile : kRibTile});
        }
    }
    return out;
}

// The parts of the picture with cuts of their own for new rows, by the original's first column of each.
constexpr std::int32_t kWindowColumn = 22;        // the map window, right of the left border
constexpr std::int32_t kRailColumn = 526;         // the rail between map window and right panel
constexpr std::int32_t kBoxesColumn = 543;        // the five boxes of the right panel
constexpr std::int32_t kRightBorderColumn = 625;  // the right border

// Where the part with the original's column `x` takes `rows` new rows. The boxes of the panel stay at the top,
// right below the stardate, and all new rows are dark space below them (#1055). Everything below row 420 moves down.
// The pipes of the two borders widen from row to row: one row repeated has no step, a longer piece shows a joint each
// time.
std::vector<RowInsert> row_inserts(std::int32_t x, std::int32_t rows) {
    if (x < kWindowColumn) {
        return {{403, 402, 403, rows}};
    }
    if (x < kRailColumn) {
        return {{400, 380, 400, rows}};  // the picture is transparent here
    }
    if (x < kBoxesColumn) {
        return {{299, 287, 299, rows}};
    }
    if (x < kRightBorderColumn) {
        return {{420, 420, 421, rows}};
    }
    return {{394, 393, 394, rows}};
}

// Where the 480 rows of a box's frame start for a star at row `at`. The star's box leaves the rows 22..147 of its frame
// free (it then stands at the bottom) or 296..421 (at the top). The star takes the place that is nearer to being free,
// with its name, which stands below it.
constexpr std::int32_t kStarAbove = 120;
constexpr std::int32_t kStarBelow = 315;
std::int32_t box_frame_top(std::int32_t at, std::int32_t room, bool box_below) noexcept {
    return std::clamp(at - (box_below ? kStarAbove : kStarBelow), 0, room);
}
std::int32_t box_frame_top(std::int32_t at, std::int32_t room) noexcept {
    return box_frame_top(at, room, at - room - kStarAbove <= std::max(kStarBelow - at, 0));
}
// The boxes stand at the right end of the original's map window for a star in its left half and at the left end
// otherwise (popup_origin, fleet_panel_layout). The widest box leaves the columns 22..179 or 370..527 free.
constexpr std::int32_t kStarLeft = 150;
constexpr std::int32_t kStarRight = 400;

}  // namespace

// The layout for a canvas, its width even, neither side below the original's.
MapLayout MapLayout::for_canvas(render::Size canvas) noexcept {
    return {.width = std::max(canvas.w / 2 * 2, kScreenSize.w), .height = std::max(canvas.h, kScreenSize.h)};
}

// How far a point of the original moves right in the wide frame.
std::int32_t MapLayout::shift(render::Point at) const noexcept {
    if (extra() == 0) {
        return 0;
    }
    if (at.y >= kMapTopRow && at.y < kBarTopRow) {
        return at.x >= kPanelColumn ? extra() : 0;
    }
    if (at.y < kMapTopRow) {
        return (at.x >= kRailCutLeft ? extra() / 2 : 0) + (at.x >= kRailCutRight ? extra() - extra() / 2 : 0);
    }
    if (long_bar) {
        return LongBar{width}.shift(at.x);
    }
    std::int32_t moved = 0;
    for (std::size_t k = 0; k < kButtons.size(); ++k) {
        if (at.x >= kButtons.at(k).ribs) {
            moved += button_growth(extra(), k);
        }
    }
    return moved;
}

render::Point MapLayout::moved(render::Point at) const noexcept {
    return {at.x + shift(at), at.y + row_shift(row_inserts(at.x, extra_rows()), at.y)};
}

render::Rect MapLayout::place(render::Rect r) const noexcept {
    const std::int32_t left = shift({r.x, r.y});
    const std::int32_t right = shift({r.x + r.w - 1, r.y});
    // The part of the picture the rectangle belongs to is the one of its middle.
    return tall_rect({r.x + left, r.y, r.w + right - left, r.h}, row_inserts(r.x + r.w / 2, extra_rows()));
}

render::Rect MapLayout::bar_button(BarButton button) const noexcept {
    if (!long_bar) {
        return {};
    }
    render::Rect out = LongBar{width}.field(button);
    out.y += extra_rows();  // the bar moves down as a whole
    return out;
}

MapLayout::BarShape MapLayout::bar_shape(std::size_t k) const {
    if (k >= (long_bar ? kLongBar : kPaintedBar)) {
        return {};
    }
    // The columns of each row, on a widened bar of the original's buttons moved with their joints.
    std::array<BarSpan, static_cast<std::size_t>(kBarButtonRows)> rows{};
    std::int32_t from = width;
    std::int32_t to = 0;
    for (std::size_t y = 0; y < rows.size(); ++y) {
        const std::int32_t row = kBarButtonTop + static_cast<std::int32_t>(y);
        BarSpan& s = rows.at(y);
        if (long_bar) {
            s = LongBar{width}.span(k, row);
        } else {
            s = painted_span(k, row);
            s = {s.from + shift({s.from, row}), s.to + shift({s.to - 1, row})};
        }
        from = std::min(from, s.from);
        to = std::max(to, s.to);
    }
    auto plate = std::make_shared<render::Sprite>();
    plate->size = {to - from, kBarButtonRows};
    plate->coding = render::Sprite::Coding::raw;
    for (const BarSpan& s : rows) {
        for (std::int32_t x = from; x < to; ++x) {
            plate->bytes.push_back(x >= s.from && x < s.to ? 1 : 0);
        }
    }
    return {{from, kBarButtonTop + extra_rows(), to - from, kBarButtonRows}, std::move(plate)};
}

// Pressed pictures cover several neighbours. Their joints also catch reflections, so only consider changes inside
// this button's painted outline. Work on the final size: the two states can have different cuts in the same row.
MapLayout::BarShape MapLayout::BarShape::moving_face(const render::Framebuffer8& frame, const render::Sprite& pressed,
                                                     render::Point at, bool letters) const {
    const render::Size size{area.w, area.h};
    render::Framebuffer8 up(size);
    up.blit(frame, {-area.x, -area.y});
    render::Framebuffer8 down = up;
    render::draw_sprite(down, pressed, {at.x - area.x, at.y - area.y}, nullptr);
    render::Framebuffer8 limit(size, plate ? 0 : 1);
    if (plate) {
        render::draw_sprite(limit, *plate, {}, nullptr);
    }

    // Ignore isolated changes. Close each row between its first and last moving pairs: equal colours in a word
    // or in the repeated ribs would otherwise punch holes in the face.
    std::vector<BarSpan> rows(static_cast<std::size_t>(area.h));
    std::int32_t widest = 0;
    for (std::int32_t y = 0; y < area.h; ++y) {
        BarSpan& row = rows.at(static_cast<std::size_t>(y));
        bool previous = false;
        for (std::int32_t x = 0; x < area.w; ++x) {
            const bool moves = limit.at({x, y}) && up.at({x, y}) != down.at({x, y});
            if (moves && previous) {
                if (row.to == 0) {
                    row.from = x - 1;
                }
                row.to = x + 1;
            }
            previous = moves;
        }
        widest = std::max(widest, row.to - row.from);
    }
    if (widest < 3) {
        return {area, {}};
    }

    // Bridge unchanged rows between moving ones. Ignore short glints above and below the plate.
    BarSpan word{area.w, 0};
    std::int32_t first = area.h, last = -1;
    for (std::int32_t y = 0; y < area.h; ++y) {
        const BarSpan row = rows.at(static_cast<std::size_t>(y));
        if ((row.to - row.from) * 2 < widest) {
            continue;
        }
        for (std::int32_t gap = last + 1; last >= 0 && gap < y; ++gap) {
            const BarSpan before = rows.at(static_cast<std::size_t>(last));
            rows.at(static_cast<std::size_t>(gap)) = {std::max(before.from, row.from), std::min(before.to, row.to)};
        }
        word = {std::min(word.from, row.from), std::max(word.to, row.to)};
        first = std::min(first, y);
        last = y;
    }
    // GAME sinks its lettering alone. Include the dark ground immediately around the word, inside the metal posts.
    if (letters) {
        first = std::max(0, first - 1);
        last = std::min(area.h - 1, last + 1);
        std::fill(rows.begin() + first, rows.begin() + last + 1,
                  BarSpan{std::max(0, word.from - 2), std::min(area.w, word.to + 2)});
    }

    // Leave one full pixel dark, including diagonals at every bend. The next three layers give the strength
    // of the light, measured from the actual contour even on a slanted side.
    render::Framebuffer8 face(size);
    for (std::int32_t y = first; y <= last; ++y) {
        const BarSpan row = rows.at(static_cast<std::size_t>(y));
        for (std::int32_t x = row.from; x < row.to; ++x) {
            face.put({x, y}, limit.at({x, y}));
        }
    }
    auto mask = std::make_shared<render::Sprite>();
    mask->size = size;
    mask->coding = render::Sprite::Coding::raw;
    mask->bytes.resize(face.pixels().size());
    for (int layer = 0; layer < 3; ++layer) {
        render::Framebuffer8 inside(size);
        for (std::int32_t y = 1; y + 1 < area.h; ++y) {
            for (std::int32_t x = 1; x + 1 < area.w; ++x) {
                const auto full = [&](std::int32_t r) {
                    return face.at({x - 1, r}) && face.at({x, r}) && face.at({x + 1, r});
                };
                if (full(y) && full(y - 1) && full(y + 1)) {
                    inside.put({x, y}, 1);
                    ++mask->bytes.at(static_cast<std::size_t>(y * area.w + x));
                }
            }
        }
        face = std::move(inside);
    }
    return {area, std::move(mask)};
}

std::vector<PictureZone> MapLayout::zones() const {
    const std::int32_t rows = extra_rows();
    const std::int32_t e = extra();
    return {{0, kWindowColumn, row_inserts(0, rows)},
            {kWindowColumn, kRailColumn + e, row_inserts(kWindowColumn, rows)},
            {kRailColumn + e, kBoxesColumn + e, row_inserts(kRailColumn, rows)},
            {kBoxesColumn + e, kRightBorderColumn + e, row_inserts(kBoxesColumn, rows)},
            {kRightBorderColumn + e, width, row_inserts(kRightBorderColumn, rows)}};
}

// For each wide column of a row the source column, -1 for none.
std::vector<std::int32_t> MapLayout::columns(std::int32_t y, std::optional<std::size_t> pressed) const {
    std::vector<std::int32_t> out;
    out.reserve(static_cast<std::size_t>(width));
    std::int32_t next = 0;
    const auto copy_to = [&](std::int32_t end) {
        for (; next < end; ++next) {
            out.push_back(next);
        }
    };
    for (const Insert& i : inserts(extra(), y, pressed)) {
        copy_to(i.at);
        for (std::int32_t n = 0; n < i.count; ++n) {
            out.push_back(i.tile == 0 ? -1 : i.at - i.tile + n % i.tile);
        }
    }
    copy_to(kScreenSize.w);
    return out;
}

namespace {

// A picture of the frame or of a pressed button, continued to the layout's columns, then to its rows, with its
// transparency.
WideFrame make_wide(const render::Sprite& frame, const MapLayout& layout, render::Point corner,
                    std::optional<std::size_t> pressed, const PixelImage* bar = nullptr) {
    // A pixel is transparent when two drawings over different grounds differ there.
    render::Framebuffer8 on_zero(kScreenSize, 0);
    render::Framebuffer8 on_one(kScreenSize, 1);
    render::draw_sprite(on_zero, frame, corner, &kWholeScreen);
    render::draw_sprite(on_one, frame, corner, &kWholeScreen);
    WideFrame out;
    out.pixels.resize({layout.width, kScreenSize.h});
    render::Framebuffer8 opaque(out.pixels.size(), 0);
    for (std::int32_t y = 0; y < kScreenSize.h; ++y) {
        const auto zero = on_zero.row(y);
        const auto one = on_one.row(y);
        const auto to = out.pixels.row(y);
        const std::vector<std::int32_t> from = layout.columns(y, pressed);
        for (std::size_t x = 0; x < from.size() && x < to.size(); ++x) {
            if (from[x] < 0) {
                continue;
            }
            const auto c = static_cast<std::size_t>(from[x]);
            to[x] = zero[c];
            opaque.row(y)[x] = zero[c] == one[c] ? 1 : 0;
        }
    }
    if (bar != nullptr) {
        for (std::int32_t y = 0; y < bar->size.h; ++y) {
            for (std::int32_t x = 0; x < bar->size.w; ++x) {
                const std::int16_t v = bar->at(x, y);
                out.pixels.put({x, kBarRow + y}, static_cast<std::uint8_t>(std::max<std::int16_t>(v, 0)));
                opaque.put({x, kBarRow + y}, v >= 0 ? 1 : 0);
            }
        }
    }
    if (layout.extra_rows() > 0) {
        const std::vector<PictureZone> zones = layout.zones();
        out.pixels = make_tall_picture(out.pixels, zones, layout.height);
        opaque = make_tall_picture(opaque, zones, layout.height);
    }
    out.opaque.assign(opaque.pixels().begin(), opaque.pixels().end());
    return out;
}

}  // namespace

WideFrame make_wide_frame(const render::Sprite& frame, const MapLayout& layout) {
    return make_wide(frame, layout, {}, std::nullopt);
}

WideFrame make_wide_frame(const render::Sprite& frame, const MapLayout& layout, const PixelImage& bar) {
    return make_wide(frame, layout, {}, std::nullopt, &bar);
}

render::Sprite make_bar_part(const PixelImage& bar, const MapLayout& layout, bool right_half) {
    // The rows and columns that the original's pictures of its pressed buttons cover, on either side of ZOOM.
    constexpr std::int32_t kFrom = 425, kTo = 477, kLeftEnd = 239, kRightStart = 306, kRightEnd = 543;
    const std::int32_t half = layout.extra() / 2;
    const std::int32_t from = right_half ? kRightStart + half : 0;
    const std::int32_t to = right_half ? kRightEnd + layout.extra() : kLeftEnd + half;
    render::Sprite out;
    out.size = {layout.width, layout.height};
    for (std::int32_t row = kFrom; row < kTo; ++row) {
        render::SpriteRun* run = nullptr;
        for (std::int32_t x = from; x < to; ++x) {
            const std::int16_t v = bar.at(x, row - kBarRow);
            if (v < 0) {
                run = nullptr;
                continue;
            }
            if (run == nullptr) {
                out.runs.push_back({.row = row + layout.extra_rows(),
                                    .skip_from = x,
                                    .column = x,
                                    .offset = static_cast<std::uint32_t>(out.bytes.size()),
                                    .count = 0});
                run = &out.runs.back();
            }
            ++run->count;
            out.bytes.push_back(static_cast<std::uint8_t>(v));
        }
    }
    return out;
}

// The same as a sprite of runs.
render::Sprite make_wide_part(const render::Sprite& part, const MapLayout& layout, render::Point corner,
                              render::Rect field) {
    std::optional<std::size_t> pressed;
    for (std::size_t k = 0; k < kButtons.size(); ++k) {
        const std::int32_t middle = field.x + field.w / 2;
        if (field.y >= kBarTopRow && middle >= kButtons.at(k).plate_left && middle < kButtons.at(k).plate_right) {
            pressed = k;
        }
    }
    const WideFrame wide = make_wide(part, layout, corner, pressed);
    render::Sprite out;
    out.size = wide.pixels.size();
    const auto pixels = wide.pixels.pixels();
    for (std::int32_t y = 0; y < out.size.h; ++y) {
        const std::size_t row = static_cast<std::size_t>(y) * static_cast<std::size_t>(out.size.w);
        for (std::int32_t x = 0; x < out.size.w; ++x) {
            const std::size_t i = row + static_cast<std::size_t>(x);
            if (wide.opaque[i] == 0) {
                continue;
            }
            if (x == 0 || wide.opaque[i - 1] == 0) {
                out.runs.push_back({.row = y,
                                    .skip_from = x,
                                    .column = x,
                                    .offset = static_cast<std::uint32_t>(out.bytes.size()),
                                    .count = 0});
            }
            ++out.runs.back().count;
            out.bytes.push_back(pixels[i]);
        }
    }
    return out;
}

// Draws the opaque pixels of the wide frame.
void draw_wide_frame(render::Framebuffer8& fb, const WideFrame& frame) noexcept {
    if (fb.size() != frame.pixels.size()) {
        return;
    }
    const auto to = fb.pixels();
    const auto from = frame.pixels.pixels();
    for (std::size_t i = 0; i < to.size(); ++i) {
        if (frame.opaque[i] != 0) {
            to[i] = from[i];
        }
    }
}

// Where the original's 640x480 go on a larger map so that a star's box leaves the star free.
render::Point map_frame_shift(render::Size canvas, render::Point star) noexcept {
    const render::Size room{std::max(canvas.w - kScreenSize.w, 0), std::max(canvas.h - kScreenSize.h, 0)};
    const std::int32_t star_column = star.x - kStarLeft <= room.w ? kStarLeft : kStarRight;
    return {std::clamp(star.x - star_column, 0, room.w) - frame_left(canvas.w, 0),
            box_frame_top(star.y, room.h) - frame_top(canvas.h, 0)};
}

render::Point map_frame_shift(render::Size canvas, render::Point star, MapBoxSide side) noexcept {
    const render::Size room{std::max(canvas.w - kScreenSize.w, 0), std::max(canvas.h - kScreenSize.h, 0)};
    return {std::clamp(star.x - (side.right ? kStarLeft : kStarRight), 0, room.w) - frame_left(canvas.w, 0),
            box_frame_top(star.y, room.h, side.below) - frame_top(canvas.h, 0)};
}

}  // namespace openmoo2::ui
