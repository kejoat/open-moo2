// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Where the parts of the campaign's chart stand on a canvas of any size (editor_chart.hpp, #1948).
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "chart_ways.hpp"
#include "editor_parts.hpp"
#include "openmoo2/ui/console_frame.hpp"
#include "openmoo2/ui/editor_chart.hpp"
#include "openmoo2/ui/reading_font.hpp"

namespace openmoo2::ui::editor_chart {

inline constexpr std::size_t kAdds = 6, kPageButtons = 4, kMapPages = 4, kGoalsPage = 2;
inline constexpr std::int32_t kLabelRows = 13;  // of the word above a field
inline constexpr std::int32_t kListGap = 4;     // between two lines of the list

// A part that is not in sight has no size.
struct Places {
    ConsoleFrame frame{};
    std::optional<ReadingFont> font{};
    std::vector<render::Rect> tabs{};  // chart, station, campaign; without the chart where that is always in sight
    render::Rect chart{};
    bool list = false;  // the chart as a list
    render::Rect adds_row{};
    std::array<render::Rect, kAdds> adds{};
    render::Rect station{}, campaign{};  // the parts of the panel with their headings
    render::Rect status{}, repair{}, show_me{}, list_all{};
    render::Point saved{};  // the right end of the lamp's word

    // The chosen station.
    render::Rect title{}, by_hand{}, picture{}, facts{};
    std::array<render::Rect, kMapPages> map_pages{};
    render::Rect map_play_on{}, map_bring{}, map_fleet{}, map_leader{};
    render::Rect awards{}, own_line{};  // silver and gold, or the points of an ending (#2929)
    std::array<render::Rect, 2> results{};
    render::Rect page_row{};
    std::array<render::Rect, kPageButtons> page_buttons{};
    render::Rect area{};
    std::size_t area_rows = 1;  // for the text; a long one leaves the last row to the counter
    std::vector<render::Rect> answers{};
    std::int32_t answers_top = 0;
    render::Rect answer_more{}, answer_less{};
    std::vector<render::Rect> ways{}, way_names{};
    std::size_t first_way = 0;  // the number of the first of them: a station written by hand can have many

    // The campaign.
    render::Rect campaign_title{};
    std::vector<render::Rect> starts{};
    std::array<render::Rect, editor::kStories> stories{}, story_words{};
    std::int32_t stories_top = 0;
    render::Rect campaign_note{}, guide{}, play_on{}, ranks{};
};

// The drawing of the chart as it was worked out last.
struct View {
    std::uint64_t version = 0;
    render::Rect area{};
    int detail = -2;  // as asked for
    std::size_t shown = 0;
    ChartDrawing drawing{};
    std::vector<std::size_t> order{};  // of the list
    std::vector<int> indent{};
    // While a way asks for its target: the stations it cannot lead to.
    std::optional<editor::WayRef> pick{};
    std::set<std::string, std::less<>> closed{};
};

}  // namespace openmoo2::ui::editor_chart
