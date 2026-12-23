// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/wide_info.hpp"

#include <algorithm>
#include <array>

#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/wide_lists.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::int32_t kListColumn = 205;     // what one more column of a technology list needs
constexpr std::int32_t kEntryColumn = 196;    // the same for the entries of the reference
constexpr std::int32_t kLongestLine = 640;    // a longer line of a text is hard to read
constexpr std::int32_t kCardStep = 183;       // a row of race cards needs at least this
constexpr std::int32_t kSecondEntries = 420;  // extra columns from which the entries stand in two columns

}  // namespace

// Columns and list width of the technology lists.
TechnologyPlaces TechnologyPlaces::for_width(std::int32_t canvas_width, int pages) noexcept {
    TechnologyPlaces p;
    p.extra = std::max(canvas_width / 2 * 2, kScreenSize.w) - kScreenSize.w;
    const int fit = p.extra < kListColumn ? 1 : (p.extra < 5 * kListColumn / 2 ? 2 : 3);
    p.columns = std::clamp(pages, 1, fit);
    const std::int32_t added = kListColumn * (p.columns - 1);
    p.list = added + (p.extra - added) / (p.columns == 1 ? 3 : 4);
    return p;
}

TechnologyPlaces TechnologyPlaces::for_canvas(render::Size canvas, int pages) noexcept {
    TechnologyPlaces p = for_width(canvas.w, pages);
    p.down = std::max(canvas.h, kScreenSize.h) - kScreenSize.h;
    return p;
}

// Places of the wide info screen.
InfoPlaces InfoPlaces::for_width(std::int32_t canvas_width) noexcept {
    return {.width = std::max(canvas_width / 2 * 2, kScreenSize.w)};
}

InfoPlaces InfoPlaces::for_canvas(render::Size canvas) noexcept {
    InfoPlaces p = for_width(canvas.w);
    p.height = std::max(canvas.h, kScreenSize.h);
    return p;
}

// Four columns show all eight empires in two rows.
std::int32_t InfoPlaces::card_rows() const noexcept {
    return card_columns() == 4 ? 2 : std::min((2 * kCardStep + down()) / kCardStep, 3);
}

// Columns and widths that grow with the canvas, up to a readable line length.
std::int32_t InfoPlaces::card_columns() const noexcept {
    return std::min((392 + extra()) / 196, 4);
}

std::int32_t InfoPlaces::topic_text() const noexcept {
    return std::min(381 + extra(), kLongestLine);
}

int InfoPlaces::entry_columns(std::size_t pages) const noexcept {
    return pages > 1 && extra() >= kSecondEntries ? 2 : 1;
}

std::int32_t InfoPlaces::entries(int columns) const noexcept {
    return columns == 2 ? kEntryColumn : std::min(extra() / 4, 60);
}

std::int32_t InfoPlaces::entry_text(int columns) const noexcept {
    return std::min(186 + extra() - entries(columns), kLongestLine);
}

// The plate with the income has a bare piece above its legend, the one with the alliances is bare metal.
RowInsert info_left_insert(InfoFrame frame, std::int32_t count) noexcept {
    return frame == InfoFrame::information ? RowInsert{.before = 338, .first = 334, .last = 338, .count = count}
                                           : RowInsert{.before = 317, .first = 309, .last = 317, .count = count};
}

// The larger background: the pipes above and below the field continued, the pipes at its sides made longer.
render::Sprite make_wide_info_background(const render::Sprite& background, render::Size canvas, InfoFrame frame) {
    const std::int32_t width = canvas.w;
    const std::int32_t extra = width - kScreenSize.w;
    const std::int32_t down = canvas.h - kScreenSize.h;
    // Pipes between two clamps: above the field from column 240 to 595, below it from 240 to 485, where the frame of
    // RETURN begins. The lower one gets darker from left to right, so only a short piece of it goes on.
    const std::array<PictureBand, 2> bands{
        {{0, 400, {{.at = 420, .count = extra, .from = 245, .length = 340}}},
         {400, kScreenSize.h, {{.at = 400, .count = extra, .from = 392, .length = 8}}}}};
    // Each pipe where it is plain, so that no ring is seen twice.
    constexpr std::int32_t kLeftPipe = 14, kMiddlePipe = 196, kField = 212, kRightPipe = 20;
    const bool report = frame == InfoFrame::report;
    const RowInsert left_pipe = report ? RowInsert{.before = 393, .first = 381, .last = 393, .count = down}
                                       : RowInsert{.before = 317, .first = 301, .last = 317, .count = down};
    const RowInsert middle_pipe = report ? RowInsert{.before = 241, .first = 229, .last = 241, .count = down}
                                         : RowInsert{.before = 239, .first = 227, .last = 239, .count = down};
    const RowInsert field{.before = 385, .first = 364, .last = 385, .count = down};
    const RowInsert right_pipe = report ? RowInsert{.before = 102, .first = 97, .last = 102, .count = down}
                                        : RowInsert{.before = 221, .first = 213, .last = 221, .count = down};
    const std::array<PictureZone, 5> zones{{{0, kLeftPipe, {left_pipe}},
                                            {kLeftPipe, kMiddlePipe, {info_left_insert(frame, down)}},
                                            {kMiddlePipe, kField, {middle_pipe}},
                                            {kField, width - kRightPipe, {field}},
                                            {width - kRightPipe, width, {right_pipe}}}};
    const auto over = [&](std::uint8_t ground) {
        render::Framebuffer8 original(kScreenSize, ground);
        render::draw_sprite(original, background, {0, 0}, &kWholeScreen);
        return make_tall_picture(make_wide_picture(original, bands, width), zones, canvas.h);
    };
    return make_holed_sprite(over(0), over(1));
}

}  // namespace openmoo2::ui
