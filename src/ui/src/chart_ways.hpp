// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Where the cards of the campaign's chart stand and how the lines between them run (#1948): right-angled, in the free
// strips between the columns and rows, so that no line ever crosses a card. Lines to the same station share their
// strip. Whole numbers only, no pictures.
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "openmoo2/editor/chart.hpp"
#include "openmoo2/render/geometry.hpp"

namespace openmoo2::ui {

// How much a card shows, and how much room there is between two of them.
struct ChartDetail {
    render::Size card{};
    std::int32_t picture = 0;  // rows of its picture, 0 = none
    std::int32_t words = 0;    // rows below that; 0 = the title has no room
    render::Size gap{};
    std::int32_t lane = 0;   // between two lines side by side
    std::int32_t thick = 0;  // of a line
};
inline constexpr std::array<ChartDetail, 5> kChartDetails{{
    {.card = {164, 112}, .picture = 68, .words = 36, .gap = {64, 34}, .lane = 10, .thick = 10},
    {.card = {124, 84}, .picture = 46, .words = 30, .gap = {52, 30}, .lane = 10, .thick = 10},
    {.card = {88, 62}, .picture = 26, .words = 28, .gap = {42, 24}, .lane = 6, .thick = 6},
    {.card = {92, 30}, .picture = 0, .words = 30, .gap = {32, 18}, .lane = 6, .thick = 4},
    {.card = {36, 16}, .picture = 0, .words = 0, .gap = {18, 10}, .lane = 2, .thick = 2},
}};
inline constexpr std::size_t kReadableDetail = 3;  // the smallest cards whose names can be read

struct ChartLine {
    editor::WayRef way{};
    std::vector<render::Point> corners{};  // from the edge of a card to the edge of the next; at least two
    bool down = false;                     // it ends at the upper edge of the card, not at the left one
    bool lost = false;                     // the way after a defeat
};
struct ChartSocket {  // where a way leaves its card
    editor::WayRef way{};
    render::Point at{};
    bool lost = false;
    bool open = false;  // the story stops there
};
struct ChartDrawing {
    std::vector<render::Rect> cards{};  // by station
    std::vector<ChartLine> lines{};
    std::vector<ChartSocket> sockets{};  // of every way, also of those that lead nowhere
    render::Size size{};                 // of the whole chart
    editor::Cell first{};                // the upper left cell
    // The cell at a point of the drawing.
    [[nodiscard]] editor::Cell cell_at(render::Point at, const ChartDetail& detail) const noexcept;
};
// The drawing with its upper left corner at 0, 0.
[[nodiscard]] ChartDrawing draw_chart(const editor::Chart& chart, const ChartDetail& detail);

inline constexpr render::Size kChartMargin{38, 12};  // the start of the story has room at the left

}  // namespace openmoo2::ui
