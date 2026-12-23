// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/wide_lists.hpp"

#include <algorithm>
#include <numeric>

#include "openmoo2/ui/colonies_list_screen.hpp"
#include "openmoo2/ui/colony_sorts.hpp"
#include "openmoo2/ui/planets_list_screen.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/wide_fleets.hpp"

namespace openmoo2::ui {
namespace {

// Adds `count` columns in two halves, so that what lies between the two cuts stays in the middle.
void add_halves(std::vector<ColumnInsert>& out, std::int32_t count, ColumnInsert left, ColumnInsert right) {
    left.count = count / 2;
    right.count = count - count / 2;
    out.push_back(left);
    out.push_back(right);
}

// Columns from .. from + count - 1 once.
ColumnInsert copy_of(std::int32_t at, std::int32_t from, std::int32_t count) {
    return {.at = at, .count = count, .from = from, .length = std::max(count, 1)};
}

// The first group of columns that fits into `room`: the columns and their widths in screen order.
template <typename Column>
std::vector<Column> first_that_fits(std::initializer_list<std::vector<Column>> groups, std::int32_t room) {
    for (const std::vector<Column>& group : groups) {
        const std::int32_t all =
            std::accumulate(group.begin(), group.end(), 0, [](std::int32_t sum, const Column& c) { return sum + c.w; });
        if (all <= room) {
            return group;
        }
    }
    return {};
}

// The total width of the columns.
template <typename Column>
std::int32_t width_of(const std::vector<Column>& columns) {
    return std::accumulate(columns.begin(), columns.end(), 0,
                           [](std::int32_t sum, const Column& c) { return sum + c.w; });
}

// Moves the sides of a help area.
void move_area(HelpArea& a, std::int32_t left, std::int32_t right) {
    a.x1 = static_cast<std::int16_t>(a.x1 + left);
    a.x2 = static_cast<std::int16_t>(a.x2 + right);
}

// A canvas width: even and at least 640.
std::int32_t canvas(std::int32_t width) {
    return std::max(width / 2 * 2, kScreenSize.w);
}

// The picture at a width; at the original's one it is only drawn.
render::Framebuffer8 picture_at(const render::Sprite& picture, const std::vector<PictureBand>& bands,
                                std::int32_t width) {
    if (width > kScreenSize.w) {
        return make_wide_picture(picture, bands, width);
    }
    render::Framebuffer8 original(kScreenSize, 0);
    render::draw_sprite(original, picture, {0, 0}, &kWholeScreen);
    return original;
}

}  // namespace

std::vector<std::int32_t> inserted_columns(std::span<const ColumnInsert> inserts) {
    std::vector<std::int32_t> out;
    std::int32_t next = 0;
    const auto copy_to = [&](std::int32_t end) {
        for (; next < end; ++next) {
            out.push_back(next);
        }
    };
    for (const ColumnInsert& i : inserts) {
        copy_to(i.at);
        for (std::int32_t n = 0; n < i.count; ++n) {
            out.push_back(i.from + n % i.length);
        }
    }
    copy_to(kScreenSize.w);
    return out;
}

render::Framebuffer8 make_wide_picture(const render::Sprite& picture, std::span<const PictureBand> bands,
                                       std::int32_t width) {
    render::Framebuffer8 original(kScreenSize, 0);
    render::draw_sprite(original, picture, {0, 0}, &kWholeScreen);
    return make_wide_picture(original, bands, width);
}

render::Framebuffer8 make_wide_picture(const render::Framebuffer8& original, std::span<const PictureBand> bands,
                                       std::int32_t width) {
    render::Framebuffer8 out({width, kScreenSize.h}, 0);
    for (const PictureBand& band : bands) {
        const std::vector<std::int32_t> from = inserted_columns(band.inserts);
        for (std::int32_t y = band.top; y < band.bottom; ++y) {
            const auto source = original.row(y);
            const auto to = out.row(y);
            for (std::size_t x = 0; x < std::min(from.size(), to.size()); ++x) {
                to[x] = source[static_cast<std::size_t>(from[x])];
            }
        }
    }
    return out;
}

render::Sprite make_holed_sprite(const render::Framebuffer8& on_zero, const render::Framebuffer8& on_one) {
    render::Sprite out;
    out.size = on_zero.size();
    for (std::int32_t y = 0; y < on_zero.height(); ++y) {
        const auto row = on_zero.row(y);
        const auto other = on_one.row(y);
        std::size_t x = 0;
        while (x < row.size()) {
            const std::size_t skip = x;
            while (x < row.size() && row[x] != other[x]) {
                ++x;
            }
            const std::size_t start = x;
            while (x < row.size() && row[x] == other[x]) {
                ++x;
            }
            if (x > start) {
                out.runs.push_back({.row = y,
                                    .skip_from = static_cast<std::int32_t>(skip),
                                    .column = static_cast<std::int32_t>(start),
                                    .offset = static_cast<std::uint32_t>(out.bytes.size()),
                                    .count = static_cast<std::uint32_t>(x - start)});
                const auto run = row.subspan(start, x - start);
                out.bytes.insert(out.bytes.end(), run.begin(), run.end());
            }
        }
    }
    return out;
}

// ---- the colonies list ------------------------------------------------------------------------------------------

// Extra width takes as many further columns as fit; the rest goes to name, jobs and queue.
ColoniesListLayout ColoniesListLayout::for_width(std::int32_t canvas_width, bool extra_sorts) {
    ColoniesListLayout l;
    l.width = canvas(canvas_width);
    l.extra_sorts = extra_sorts;
    if (l.extra() == 0) {
        return l;
    }
    using enum ColonyColumn;
    constexpr std::int32_t kPopulation = 54, kNumber = 40, kMorale = 46, kPollution = 44;
    l.columns = first_that_fits<Column>({{{population, 0, kPopulation},
                                          {morale, 0, kMorale},
                                          {food, 0, kNumber},
                                          {industry, 0, kNumber},
                                          {pollution, 0, kPollution},
                                          {science, 0, kNumber},
                                          {bc, 0, kNumber}},
                                         {{population, 0, kPopulation},
                                          {morale, 0, kMorale},
                                          {food, 0, kNumber},
                                          {industry, 0, kNumber},
                                          {science, 0, kNumber},
                                          {bc, 0, kNumber}},
                                         {{population, 0, kPopulation},
                                          {food, 0, kNumber},
                                          {industry, 0, kNumber},
                                          {science, 0, kNumber},
                                          {bc, 0, kNumber}},
                                         {{population, 0, kPopulation}, {morale, 0, kMorale}},
                                         {{population, 0, kPopulation}}},
                                        l.extra());
    // What is left makes the original's columns wider: room for longer names and texts, colonists stand less close.
    const std::int32_t rest = l.extra() - width_of(l.columns);
    l.name_growth = std::min(rest / 5, 50);
    const std::int32_t job = std::max((rest - l.name_growth - 80) / 3, (rest - l.name_growth) / 5);
    l.queue_growth = rest - l.name_growth - 3 * job;
    std::int32_t moved = l.name_growth;
    for (std::size_t j = 0; j < l.pop_x.size(); ++j) {
        l.pop_x[j] += moved;
        moved += job;
        l.pop_limit[j] += moved;
    }
    constexpr std::int32_t kLine = 510;  // the line between the scientists and the building column
    std::int32_t x = kLine + moved;
    for (Column& c : l.columns) {
        c.x = x;
        x += c.w;
    }
    l.queue_x += l.extra() - l.queue_growth;
    return l;
}

ColoniesListLayout ColoniesListLayout::for_canvas(render::Size canvas_size, bool extra_sorts) {
    ColoniesListLayout l = for_width(canvas_size.w, extra_sorts);
    l.height = std::max(canvas_size.h, kScreenSize.h);
    return l;
}

std::size_t ColoniesListLayout::rows() const noexcept {
    return kListRows + static_cast<std::size_t>(down() / kListRowPitch);
}

std::int32_t ColoniesListLayout::boxes_down() const noexcept {
    return down() / kListRowPitch * kListRowPitch;
}

std::int32_t ColoniesListLayout::bar_height() const noexcept {
    return kListBarHeight + boxes_down();
}

// New lines are copies of the last but one; the original's last line stays the last.
std::int32_t ColoniesListLayout::buy_y(std::size_t row) const noexcept {
    constexpr std::size_t kCopied = kListRows - 2;
    return row < kCopied ? kListBuyY[row]
                         : kListBuyY[kCopied] + kListRowPitch * static_cast<std::int32_t>(row - kCopied);
}

std::size_t ColoniesListLayout::buy_picture(std::size_t row) const noexcept {
    return row + 1 >= rows() ? kListRows - 1 : std::min(row, kListRows - 2);
}

std::vector<RowInsert> ColoniesListLayout::row_inserts() const {
    return {{.before = 311, .first = 280, .last = 311, .count = boxes_down()},
            {.before = 437, .first = 435, .last = 437, .count = down() - boxes_down()}};
}

render::Framebuffer8 make_colonies_picture(const render::Sprite& picture, const ColoniesListLayout& layout) {
    const render::Framebuffer8 wide = picture_at(picture, layout.bands(), layout.width);
    const std::vector<RowInsert> inserts = layout.row_inserts();
    const std::array<PictureZone, 1> zones{{{.left = 0, .right = layout.width, .inserts = inserts}}};
    render::Framebuffer8 out = make_tall_picture(wide, zones, layout.height);
    // The star field of the small map has no pattern: other stars of it fill the new rows, not lines of one star.
    constexpr render::Rect kStars{382, 352, 124, 84};
    const std::array<render::Rect, 1> field{{{kStars.x + layout.extra(), kStars.y, kStars.w, kStars.h}}};
    fill_with_plate(out, wide,
                    {field.front().x, inserts.back().before + layout.boxes_down(), kStars.w, inserts.back().count},
                    field, 1);
    return out;
}

const ColoniesListLayout::Column* ColoniesListLayout::column(ColonyColumn what) const noexcept {
    const auto c = std::ranges::find(columns, what, &Column::what);
    return c == columns.end() ? nullptr : &*c;
}

bool ColoniesListLayout::sorts_in_one_row() const noexcept {
    return extra_sorts && extra() >= kAllSortsNeed;
}

std::int32_t ColoniesListLayout::sort_x(std::size_t button) const noexcept {
    if (sorts_in_one_row()) {
        return one_row_sort_x(button, extra());
    }
    return button < kSortCount ? spread_sort_x(button) : page_sort_x(button - kSortCount, extra());
}

std::int32_t ColoniesListLayout::spread_sort_x(std::size_t button) const noexcept {
    return kListSortX[button] + extra() * static_cast<std::int32_t>(button) / static_cast<std::int32_t>(kSortCount - 1);
}

std::vector<PictureBand> ColoniesListLayout::bands() const {
    // Places and tiles were chosen by comparing columns of the picture: neighbours there are nearly alike in every row
    // of the band. The lettering of the headings lies in the rows 15..27 only.
    constexpr std::int32_t kLine = 510;
    const std::int32_t name = name_growth;
    const std::array<std::int32_t, 3> jobs{pop_limit[0] - pop_x[0] - 135, pop_limit[1] - pop_x[1] - 142,
                                           pop_limit[2] - pop_x[2] - 134};
    const std::int32_t half = extra() / 2;

    const auto headings = [&](bool letters) {
        std::vector<ColumnInsert> out;
        add_halves(out, name, {.at = 18, .from = 14, .length = 4}, {.at = 90, .from = 82, .length = 8});
        add_halves(out, jobs[0], {.at = 110, .from = 106, .length = 4}, {.at = 222, .from = 217, .length = 5});
        add_halves(out, jobs[1], {.at = 252, .from = 244, .length = 8}, {.at = 360, .from = 356, .length = 8});
        add_halves(out, jobs[2], {.at = 390, .from = 386, .length = 4}, {.at = 500, .from = 498, .length = 4});
        for (const Column& c : columns) {  // both ends of the scientists' plate, plain between them
            out.push_back(copy_of(kLine, 376, 10));
            out.push_back({.at = kLine, .count = c.w - 22, .from = 356, .length = 8});
            out.push_back(copy_of(kLine, 498, 12));
        }
        const std::int32_t left = letters ? 515 : 540;
        add_halves(out, queue_growth, {.at = left, .from = 386, .length = 4}, {.at = 608, .from = 606, .length = 4});
        return out;
    };
    std::vector<ColumnInsert> rows{{.at = 90, .count = name, .from = 54, .length = 36},
                                   {.at = 228, .count = jobs[0], .from = 168, .length = 60},
                                   {.at = 356, .count = jobs[1], .from = 272, .length = 84},
                                   {.at = 500, .count = jobs[2], .from = 442, .length = 58}};
    for (const Column& c : columns) {
        rows.push_back(copy_of(kLine, 376, c.w - 12));
        rows.push_back(copy_of(kLine, 498, 12));
    }
    rows.push_back({.at = 590, .count = queue_growth, .from = 552, .length = 38});

    std::vector<ColumnInsert> sort;
    for (std::size_t k = 1; k < kSortCount; ++k) {
        sort.push_back({.at = kListSortX[k],
                        .count = spread_sort_x(k) - kListSortX[k] - spread_sort_x(k - 1) + kListSortX[k - 1],
                        .from = kListSortX[k]});
    }

    return {{0, 9, {{.at = 275, .count = half, .from = 275}, {.at = 440, .count = extra() - half, .from = 440}}},
            {9, 15, headings(false)},
            {15, 28, headings(true)},
            {28, 34, headings(false)},
            {34, 344, std::move(rows)},
            {344, 443, {{.at = 366, .count = extra(), .from = 111, .length = 255}}},
            {443, 471, std::move(sort)},
            {471, 480, {{.at = 190, .count = half, .from = 190}, {.at = 440, .count = extra() - half, .from = 440}}}};
}

// The help areas moved with the columns.
ScreenHelp ColoniesListLayout::help() const {
    ScreenHelp out = help::colonies();
    if (original_size()) {
        return out;
    }
    const std::vector<RowInsert> new_rows = row_inserts();
    constexpr std::int32_t kBoxes = 345, kSort = 444;
    for (HelpArea& a : out.areas) {
        if (a.x1 <= 1 && a.x2 >= 638) {  // the whole screen
            move_area(a, 0, extra());
        } else if (a.y1 < kBoxes) {
            if (a.x1 < kListPopX[0] - 4) {
                move_area(a, 0, name_growth);
            } else if (a.x1 < 510) {
                const std::size_t job = a.x1 < kListPopX[1] ? 0 : a.x1 < kListPopX[2] - 1 ? 1 : 2;
                move_area(a, pop_x[job] - kListPopX[job], pop_limit[job] - kListPopLimit[job]);
            } else {
                move_area(a, a.x1 < kListBuyX - 4 ? queue_x - 512 : extra(), extra());
            }
        } else if (a.y1 < kSort) {
            constexpr std::int32_t kIcons = 101, kMap = 381;
            move_area(a, a.x1 < kMap ? 0 : extra(), a.x1 < kIcons ? 0 : extra());
        } else if (a.x1 >= 530) {
            move_area(a, extra(), extra());  // RETURN
        } else {
            std::size_t k = kSortCount - 1;
            while (k > 0 && a.x1 < kListSortX[k] - 1) {
                --k;
            }
            move_area(a, sort_x(k) - kListSortX[k], sort_x(k) - kListSortX[k]);
        }
        tall_area(a, new_rows);
    }
    return out;
}

// ---- the planets list -------------------------------------------------------------------------------------------

namespace {

// The plate of a heading: the columns before which the halves of its growth go, left and right of the lettering.
constexpr std::array<std::array<std::int32_t, 2>, kPlanetFacts> kPlanetHeadingCuts{
    {{33, 90}, {113, 167}, {187, 250}, {280, 342}, {369, 403}}};
// The rows below: one cut per column, filled with plain columns of the same table column.
constexpr std::array<ColumnInsert, kPlanetFacts> kPlanetRowCuts{{{.at = 97, .from = 89, .length = 8},
                                                                 {.at = 167, .from = 119, .length = 45},
                                                                 {.at = 256, .from = 179, .length = 77},
                                                                 {.at = 350, .from = 265, .length = 85},
                                                                 {.at = 403, .from = 359, .length = 44}}};
constexpr std::int32_t kTableEnd = 416;    // the line right of the size column
constexpr std::int32_t kNewColumns = 404;  // new columns go before this one: the table keeps its right border

// Columns between the parts of the picture that get their new rows at places of their own.
constexpr std::int32_t kLeftRail = 10, kBarLeft = 421, kPanelLeft = 435, kMapLeft = 443, kMapRight = 622,
                       kRightRail = 626;
// A new line is a copy of the last but one.
constexpr std::int32_t kLineHeight = 55;
constexpr std::size_t kCopiedLine = kPlanetRows - 2;
constexpr std::int32_t kLineTop = 421;  // of the last line, below the border

}  // namespace

// Further columns as they fit; the rest is shared between all columns.
PlanetsListLayout PlanetsListLayout::for_width(std::int32_t canvas_width) {
    PlanetsListLayout l;
    l.width = canvas(canvas_width);
    if (l.extra() == 0) {
        return l;
    }
    using enum PlanetColumn;
    constexpr std::int32_t kDistance = 58, kSpecial = 80, kOwner = 76;
    l.columns = first_that_fits<Column>({{{distance, 0, kDistance}, {special, 0, kSpecial}, {owner, 0, kOwner}},
                                         {{distance, 0, kDistance}, {special, 0, kSpecial}},
                                         {{distance, 0, kDistance}}},
                                        l.extra());
    const std::int32_t rest = l.extra() - width_of(l.columns);
    const std::int32_t share = rest / static_cast<std::int32_t>(kPlanetFacts + l.columns.size());
    l.growth.fill(share);
    l.growth[0] = rest - share * static_cast<std::int32_t>(kPlanetFacts - 1 + l.columns.size());
    std::int32_t moved = 0;
    for (std::size_t c = 0; c < kPlanetFacts; ++c) {
        l.centre[c] += moved + l.growth[c] / 2;
        moved += l.growth[c];
    }
    std::int32_t x = kTableEnd + moved;
    for (Column& c : l.columns) {
        c.x = x;
        c.w += share;
        x += c.w;
    }
    return l;
}

PlanetsListLayout PlanetsListLayout::for_canvas(render::Size canvas_size) {
    PlanetsListLayout l = for_width(canvas_size.w);
    l.height = std::max(canvas_size.h, kScreenSize.h);
    return l;
}

std::size_t PlanetsListLayout::rows() const noexcept {
    return kPlanetRows + static_cast<std::size_t>(down() / kLineHeight);
}

std::int32_t PlanetsListLayout::row_delta(std::size_t row) const noexcept {
    const std::size_t all = rows();
    const std::int32_t rest = down() % kLineHeight;
    std::int32_t at = 0;
    if (row + 1 >= all) {  // the last line and the end of the table
        at = kPlanetRowDelta[row + 1 == all ? kPlanetRows - 1 : kPlanetRows] + down() - rest;
    } else if (row <= kCopiedLine) {
        at = kPlanetRowDelta[row];
    } else {
        at = kPlanetRowDelta[kCopiedLine] + kLineHeight * static_cast<std::int32_t>(row - kCopiedLine);
    }
    return at + rest * static_cast<std::int32_t>(std::min(row, all)) / static_cast<std::int32_t>(all);
}

std::int32_t PlanetsListLayout::row_growth(std::size_t row) const noexcept {
    const auto all = static_cast<std::int32_t>(rows());
    const std::int32_t rest = down() % kLineHeight;
    const auto r = static_cast<std::int32_t>(row);
    return rest * (r + 1) / all - rest * r / all;
}

std::int32_t PlanetsListLayout::content_delta(std::size_t row) const noexcept {
    return row_delta(row) + row_growth(row) / 2;
}

std::int32_t PlanetsListLayout::track() const noexcept {
    return kPlanetTrackLength + down();
}

render::Rect PlanetsListLayout::map_box() const noexcept {
    constexpr std::int32_t kProportion = kPlanetMapBox.w * 400 / 506;  // the galaxy's
    const std::int32_t more = std::min(down(), kProportion - kPlanetMapBox.h);
    return {kPlanetMapBox.x + extra(), kPlanetMapBox.y + (down() - more) / 2, kPlanetMapBox.w, kPlanetMapBox.h + more};
}

// Inside every line some plain rows; the new lines before the last one.
std::vector<RowInsert> PlanetsListLayout::table_inserts() const {
    constexpr std::int32_t kInLine = 10;  // plain below the border and its round corners
    const auto higher = [this](std::size_t row, std::int32_t at) {
        return RowInsert{.before = at, .first = at - 2, .last = at, .count = row_growth(row)};
    };
    std::vector<RowInsert> out;
    for (std::size_t r = 0; r <= kCopiedLine; ++r) {
        out.push_back(higher(r, kPlanetFieldTop + kPlanetRowDelta[r] + kInLine));
    }
    constexpr std::int32_t kCopy = kLineTop - kLineHeight, kCopyCut = kCopy + kInLine;
    for (std::size_t r = kCopiedLine + 1; r + 1 < rows(); ++r) {
        out.push_back({.before = kLineTop, .first = kCopy, .last = kCopyCut, .count = kInLine});
        out.push_back({.before = kLineTop, .first = kCopyCut - 2, .last = kCopyCut, .count = row_growth(r)});
        out.push_back({.before = kLineTop, .first = kCopyCut, .last = kLineTop, .count = kLineHeight - kInLine});
    }
    out.push_back(higher(rows() - 1, kPlanetFieldTop + kPlanetRowDelta[kPlanetRows - 1] + kInLine));
    return out;
}

std::vector<RowInsert> PlanetsListLayout::bar_inserts() const {
    return {{.before = 440, .first = 425, .last = 440, .count = down()}};
}

std::vector<RowInsert> PlanetsListLayout::panel_inserts() const {
    return {{.before = 105, .first = 90, .last = 105, .count = down()}};
}

render::Framebuffer8 make_planets_picture(const render::Sprite& picture, const PlanetsListLayout& layout) {
    const std::int32_t dx = layout.extra();
    const std::vector<RowInsert> rail{{.before = 290, .first = 260, .last = 290, .count = layout.down()}};
    // The stripes of the small map go on from above down to its frame.
    std::vector<RowInsert> stripes;
    add_continued_rows(stripes, {.before = 133, .first = 118, .last = 121, .count = layout.down()});
    const std::array<PictureZone, 7> zones{
        {{.left = 0, .right = kLeftRail, .inserts = rail},
         {.left = kLeftRail, .right = kBarLeft + dx, .inserts = layout.table_inserts()},
         {.left = kBarLeft + dx, .right = kPanelLeft + dx, .inserts = layout.bar_inserts()},
         {.left = kPanelLeft + dx, .right = kMapLeft + dx, .inserts = layout.panel_inserts()},
         {.left = kMapLeft + dx, .right = kMapRight + dx, .inserts = stripes},
         {.left = kMapRight + dx, .right = kRightRail + dx, .inserts = layout.panel_inserts()},
         {.left = kRightRail + dx, .right = layout.width, .inserts = rail}}};
    return make_tall_picture(picture_at(picture, layout.bands(), layout.width), zones, layout.height);
}

const PlanetsListLayout::Column* PlanetsListLayout::column(PlanetColumn what) const noexcept {
    const auto c = std::ranges::find(columns, what, &Column::what);
    return c == columns.end() ? nullptr : &*c;
}

// Where the planets list's picture is widened, per band of rows.
std::vector<PictureBand> PlanetsListLayout::bands() const {
    const std::int32_t half = extra() / 2;
    constexpr std::int32_t kPlate = 249, kPlateLength = 8;  // plain columns of the gravity plate
    std::vector<ColumnInsert> headings;
    std::vector<ColumnInsert> rows;
    for (std::size_t c = 0; c < kPlanetFacts; ++c) {
        add_halves(headings, growth[c], {.at = kPlanetHeadingCuts[c][0], .from = kPlate, .length = kPlateLength},
                   {.at = kPlanetHeadingCuts[c][1], .from = kPlate, .length = kPlateLength});
        rows.push_back(kPlanetRowCuts[c]);
        rows.back().count = growth[c];
    }
    if (!columns.empty()) {
        // The size column ends like the gravity column; the last new one ends with the table's border.
        constexpr std::int32_t kEnd = 12;
        const ColumnInsert end = copy_of(kNewColumns, 250, kEnd);
        headings.push_back(end);
        rows.push_back(end);
        for (std::size_t i = 0; i < columns.size(); ++i) {
            const std::int32_t w = columns[i].w - kEnd;
            headings.push_back(copy_of(kNewColumns, 173, 14));
            headings.push_back({.at = kNewColumns, .count = w - 14, .from = kPlate, .length = kPlateLength});
            rows.push_back(copy_of(kNewColumns, 173, std::min(w, 77)));
            rows.push_back({.at = kNewColumns, .count = std::max(w - 77, 0), .from = 179, .length = 71});
            if (i + 1 < columns.size()) {
                headings.push_back(end);
                rows.push_back(end);
            }
        }
    }
    return {{0, 12, {{.at = 150, .count = half, .from = 150}, {.at = 320, .count = extra() - half, .from = 320}}},
            {12, 35, std::move(headings)},
            {35, 472, std::move(rows)},
            {472, 480, {{.at = 160, .count = half, .from = 160}, {.at = 300, .count = extra() - half, .from = 300}}}};
}

// The help areas moved with the table.
ScreenHelp PlanetsListLayout::help() const {
    ScreenHelp out = help::planets();
    for (HelpArea& a : out.areas) {
        tall_area(a, a.x1 < kBarLeft ? table_inserts() : a.x1 < kPanelLeft ? bar_inserts() : panel_inserts());
        move_area(a, a.x1 < kPlanetTrackAt.x - 1 ? 0 : extra(), extra());
    }
    return out;
}

}  // namespace openmoo2::ui
