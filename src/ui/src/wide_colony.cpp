// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/wide_colony.hpp"

#include <algorithm>

#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {
namespace {

// Widths of the colony screen's groups.
constexpr std::int32_t kSystemMost = 56;     // more than the longest line of a planet needs
constexpr std::int32_t kSendBoxWidth = 472;  // the box with the colonies
// Columns between the groups of the panel, where the help areas are told apart.
constexpr std::int32_t kAfterSystem = 122;
constexpr std::int32_t kAfterProduction = 306;
constexpr std::int32_t kAfterColonists = 515;
constexpr std::int32_t kPanelRows = 159;
constexpr std::int32_t kSkyRow = 200;  // nothing of the frame is there, in every column

void move_area(HelpArea& a, std::int32_t left, std::int32_t right) {
    a.x1 = static_cast<std::int16_t>(a.x1 + left);
    a.x2 = static_cast<std::int16_t>(a.x2 + right);
}

}  // namespace

// Shares the extra width between system, production and colonists.
ColonyPlaces ColonyPlaces::for_canvas(render::Size canvas) {
    ColonyPlaces p;
    p.width = std::max(canvas.w / 2 * 2, kScreenSize.w);
    p.rows = std::max(canvas.h - kScreenSize.h, 0);
    p.system = std::min(p.extra() / 8, kSystemMost);
    // A colonist needs 30 columns and a production icon 20.
    p.production = (p.extra() - p.system) * 2 / 5;
    p.colonists = p.extra() - p.system - p.production;
    return p;
}

// Places for the surface view, which only centres.
ColonyPlaces ColonyPlaces::landscape_at(render::Point corner) noexcept {
    ColonyPlaces p;
    p.width = kScreenSize.w + 2 * std::max(corner.x, 0);
    p.rows = std::max(corner.y, 0);
    return p;
}

// Where the box for sending colonists stands.
std::int32_t ColonyPlaces::send_box_x() const noexcept {
    return extra() == 0 ? 0 : (width - kSendBoxWidth) / 2;
}

// Where the colony picture is cut, by row.
std::vector<PictureBand> ColonyPlaces::bands() const {
    // The rails and the lines between the rows are continued where they have one shade for a while, the fields between
    // them, black with a few stars, from a wider range. The clamps on the rails stay where they are.
    const ColumnInsert left_top{.at = 57, .count = system, .from = 45, .length = 12};
    const ColumnInsert left_field{.at = 102, .count = system, .from = 14, .length = 88};
    const ColumnInsert left_bottom{.at = 72, .count = system, .from = 60, .length = 12};
    const ColumnInsert icons_top{.at = 177, .count = production, .from = 137, .length = 40};
    const ColumnInsert icons_field{.at = 298, .count = production, .from = 160, .length = 138};
    const ColumnInsert icons_line{.at = 279, .count = production, .from = 255, .length = 24};
    const ColumnInsert icons_bottom{.at = 202, .count = production, .from = 178, .length = 24};
    const ColumnInsert pops_top{.at = 431, .count = colonists, .from = 407, .length = 24};
    const ColumnInsert pops_field{.at = 500, .count = colonists, .from = 320, .length = 180};
    const ColumnInsert pops_line{.at = 356, .count = colonists, .from = 316, .length = 40};
    // Beside the plates and the tab below the colonists there is nothing: such columns are taken from column 200.
    const ColumnInsert to_tab{.at = 290, .count = transport_x(), .from = 200, .length = 1};
    const ColumnInsert from_tab{.at = 530, .count = extra() - transport_x(), .from = 200, .length = 1};
    const ColumnInsert to_plates{.at = 530, .count = extra(), .from = 200, .length = 1};
    return {{0, 30, {left_top, icons_top, pops_top}},
            {30, 57, {left_field, icons_field, pops_field}},
            {57, 61, {left_field, icons_line, pops_line}},
            {61, 87, {left_field, icons_field, pops_field}},
            {87, 91, {left_field, icons_field, pops_line}},
            {91, 117, {left_field, icons_field, pops_field}},
            {117, 121, {left_field, icons_field, pops_line}},
            {121, 147, {left_field, icons_field, pops_field}},
            {147, kPanelRows, {left_bottom, icons_bottom, pops_line}},
            {kPanelRows, kSkyRow, {to_tab, from_tab}},
            {kSkyRow, kScreenSize.h, {to_plates}}};
}

// The sky below the panel.
std::vector<RowInsert> ColonyPlaces::cuts() const {
    return {{.before = kSkyRow, .first = kSkyRow - 1, .last = kSkyRow, .count = rows}};
}

// The help areas moved with their groups.
ScreenHelp ColonyPlaces::help() const {
    ScreenHelp out = help::colony();
    if (original()) {
        return out;
    }
    const std::vector<RowInsert> tall = cuts();
    for (HelpArea& a : out.areas) {
        a.y1 = static_cast<std::int16_t>(a.y1 + row_shift(tall, a.y1));
        a.y2 = static_cast<std::int16_t>(a.y2 + row_shift(tall, a.y2));
        if (a.y1 > kPanelRows) {
            const std::int32_t by = a.x1 < kAfterSystem ? 0 : right_x();  // the garrison; LEADERS and RETURN
            move_area(a, by, by);
        } else if (a.x1 == 0) {  // the whole top
            move_area(a, 0, extra());
        } else if (a.x1 < kAfterSystem) {
            move_area(a, 0, system);
        } else if (a.x2 < kAfterProduction) {
            move_area(a, production_x(), colonists_x());
        } else if (a.x1 < kAfterProduction) {  // the colony's name
            move_area(a, production_x(), right_x());
        } else if (a.x1 < kAfterColonists && a.y1 > 15) {
            move_area(a, colonists_x(), right_x());
        } else {
            move_area(a, right_x(), right_x());
        }
    }
    return out;
}

// The larger frame with its holes kept.
render::Sprite make_wide_colony_frame(const render::Sprite& frame, const ColonyPlaces& places) {
    render::Framebuffer8 on_zero(kScreenSize, 0);
    render::Framebuffer8 on_one(kScreenSize, 1);
    render::draw_sprite(on_zero, frame, {0, 0}, &kWholeScreen);
    render::draw_sprite(on_one, frame, {0, 0}, &kWholeScreen);
    const std::vector<PictureBand> bands = places.bands();
    const std::vector<PictureZone> zones{{0, places.width, places.cuts()}};
    const auto larger = [&](const render::Framebuffer8& picture) {
        return make_tall_picture(make_wide_picture(picture, bands, places.width), zones, kScreenSize.h + places.rows);
    };
    render::Sprite out = make_holed_sprite(larger(on_zero), larger(on_one));
    out.translucent = frame.translucent;
    return out;
}

}  // namespace openmoo2::ui
