// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "chart_ways.hpp"

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <string_view>
#include <utility>

namespace openmoo2::ui {

using editor::Cell;
using editor::Chart;
using editor::ChartStation;
using editor::ChartWay;
using editor::WayKind;

namespace {

// Strips between the cards: that right of a column, that below a row. Each target has a lane of its own in a strip, as
// far as there are any.
class Lanes {
public:
    Lanes(std::int32_t room, std::int32_t pitch) : count_(std::max(room / std::max(pitch, 1), 1)), pitch_(pitch) {}
    std::int32_t at(int strip, std::string_view target) {
        std::map<std::string_view, std::int32_t>& lanes = strips_[strip];
        const auto next = static_cast<std::int32_t>(lanes.size());
        return lanes.emplace(target, next).first->second % count_ * pitch_;
    }

private:
    std::int32_t count_, pitch_;
    std::map<int, std::map<std::string_view, std::int32_t>> strips_{};
};

class Router {
public:
    Router(const Chart& chart, const ChartDetail& detail, Cell first)
        : chart_(chart),
          detail_(detail),
          first_(first),
          across_(detail.gap.w - kBeforeCard - detail.thick, detail.lane),
          along_(detail.gap.h - detail.thick, detail.lane) {
        for (const ChartStation& s : chart.stations) {
            taken_.insert(s.cell);
        }
    }

    [[nodiscard]] render::Rect card(Cell c) const {
        return {kChartMargin.w + (c.column - first_.column) * (detail_.card.w + detail_.gap.w),
                kChartMargin.h + (c.row - first_.row) * (detail_.card.h + detail_.gap.h), detail_.card.w,
                detail_.card.h};
    }

    // Where the way number `way` of a station leaves its card: a defeat below, all others at the right.
    [[nodiscard]] render::Point socket(const ChartStation& s, std::size_t way) const {
        const render::Rect r = card(s.cell);
        if (s.ways[way].kind == WayKind::lost) {
            return {r.x + r.w / 2, r.y + r.h};
        }
        std::int32_t count = 0, before = 0;
        for (std::size_t i = 0; i < s.ways.size(); ++i) {
            if (s.ways[i].kind != WayKind::lost) {
                before += i < way ? 1 : 0;
                ++count;
            }
        }
        // The first one straight on from the middle, more of them below it.
        constexpr std::int32_t kFromCorner = 6;
        const std::int32_t y = r.h / 2 + (count > 1 ? before * (r.h / 2 - kFromCorner) / (count - 1) : 0);
        return {r.x + r.w, r.y + y};
    }

    [[nodiscard]] ChartLine line(const ChartStation& from, std::size_t way, const ChartStation& to) {
        const bool lost = from.ways[way].kind == WayKind::lost;
        ChartLine out{.way = {from.id, way}, .lost = lost};
        const Cell a = from.cell, b = to.cell;
        const render::Rect target = card(b);
        const render::Point begin = socket(from, way), end{target.x, target.y + target.h / 2};
        out.corners.push_back(begin);
        const auto turn = [&](render::Point p) {
            if (out.corners.back() != p) {
                out.corners.push_back(p);
            }
        };
        if (lost && a.column == b.column && b.row > a.row && free_down(a.column, a.row + 1, b.row)) {
            turn({begin.x, target.y});
            out.down = true;
            return out;
        }
        const bool ahead = b.column > a.column;
        if (!lost && ahead && free_across(b.row, a.column + 1, b.column)) {
            // Up or down behind the own card, then straight on.
            if (begin.y != end.y) {
                const std::int32_t x = lane_across(a.column, to.id);
                turn({x, begin.y});
                turn({x, end.y});
            }
            turn(end);
            return out;
        }
        const std::int32_t last = lane_across(b.column - 1, to.id);
        if (!lost && ahead && begin.y == socket(from, 0).y && free_across(a.row, a.column + 1, b.column)) {
            turn({last, begin.y});
            turn({last, end.y});
            turn(end);
            return out;
        }
        // Along the strip below the own row.
        const std::int32_t below = lane_along(a.row, to.id);
        if (!lost) {
            const std::int32_t x = lane_across(a.column, to.id);
            turn({x, begin.y});
            turn({x, below});
        } else {
            turn({begin.x, below});
        }
        turn({last, below});
        turn({last, end.y});
        turn(end);
        return out;
    }

    // The start of the story has a short line of its own.
    [[nodiscard]] ChartLine start(std::size_t way, const ChartStation& to) const {
        const render::Rect r = card(to.cell);
        constexpr std::int32_t kLong = 30;
        return {.way = {{}, way},
                .corners = {{r.x - std::min(kLong, room_before(to.cell)), r.y + r.h / 2}, {r.x, r.y + r.h / 2}}};
    }

private:
    static constexpr std::int32_t kBeforeCard = 10;  // the head of a line

    [[nodiscard]] std::int32_t room_before(Cell c) const {
        return c.column == first_.column ? kChartMargin.w : std::max(detail_.gap.w - 4, 12);
    }
    [[nodiscard]] bool free_across(int row, int from, int to) const {
        for (int c = from; c < to; ++c) {
            if (taken_.contains({c, row})) {
                return false;
            }
        }
        return true;
    }
    [[nodiscard]] bool free_down(int column, int from, int to) const {
        for (int r = from; r < to; ++r) {
            if (taken_.contains({column, r})) {
                return false;
            }
        }
        return true;
    }
    // The strip right of a column, that below a row.
    [[nodiscard]] std::int32_t lane_across(int column, std::string_view target) {
        const render::Rect r = card({column, first_.row});
        return std::max(r.x + r.w + detail_.thick / 2 + 1 + across_.at(column, target), 4);
    }
    [[nodiscard]] std::int32_t lane_along(int row, std::string_view target) {
        const render::Rect r = card({first_.column, row});
        return r.y + r.h + detail_.thick / 2 + 1 + along_.at(row, target);
    }

    const Chart& chart_;
    ChartDetail detail_;
    Cell first_;
    Lanes across_, along_;
    std::set<Cell> taken_{};
};

}  // namespace

Cell ChartDrawing::cell_at(render::Point at, const ChartDetail& detail) const noexcept {
    // Half of the gap belongs to each side; before the first cell the numbers go on below it.
    const auto part = [](std::int32_t place, std::int32_t whole) {
        return place >= 0 ? place / whole : -((whole - 1 - place) / whole);
    };
    return {first.column + part(at.x - kChartMargin.w + detail.gap.w / 2, detail.card.w + detail.gap.w),
            first.row + part(at.y - kChartMargin.h + detail.gap.h / 2, detail.card.h + detail.gap.h)};
}

ChartDrawing draw_chart(const Chart& chart, const ChartDetail& detail) {
    ChartDrawing out;
    if (chart.stations.empty()) {
        return out;
    }
    Cell last = out.first = chart.stations.front().cell;
    std::map<std::string_view, const ChartStation*> by_id;
    for (const ChartStation& s : chart.stations) {
        out.first = {std::min(out.first.column, s.cell.column), std::min(out.first.row, s.cell.row)};
        last = {std::max(last.column, s.cell.column), std::max(last.row, s.cell.row)};
        by_id.emplace(s.id, &s);
    }
    Router router(chart, detail, out.first);
    const render::Rect corner = router.card(last);
    out.size = {corner.x + corner.w + kChartMargin.h, corner.y + corner.h + detail.gap.h};
    const auto station = [&](std::string_view id) {
        const auto at = by_id.find(id);
        return at != by_id.end() ? at->second : nullptr;
    };
    for (std::size_t w = 0; w < chart.start.size(); ++w) {
        if (const ChartStation* to = station(chart.start[w].to)) {
            out.lines.push_back(router.start(w, *to));
        }
    }
    for (const ChartStation& s : chart.stations) {
        out.cards.push_back(router.card(s.cell));
        for (std::size_t w = 0; w < s.ways.size(); ++w) {
            out.sockets.push_back({{s.id, w}, router.socket(s, w), s.ways[w].kind == WayKind::lost, s.ways[w].open()});
            if (const ChartStation* to = station(s.ways[w].to)) {
                out.lines.push_back(router.line(s, w, *to));
            }
        }
    }
    return out;
}

}  // namespace openmoo2::ui
