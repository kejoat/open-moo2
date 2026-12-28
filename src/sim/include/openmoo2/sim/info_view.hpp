// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the information screen of the galaxy map shows to one empire (docs/re/info-screen.md): the income chart at the
// left, and the facts behind its pages: the history graph, the technology lists, the race statistics. Plain records
// made from the game state; pure integer functions, read-only.
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "openmoo2/sim/report_tabs.hpp"
#include "openmoo2/sim/summary_messages.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::sim {

inline constexpr std::size_t kInfoPages = 5;        // history graph, technologies, race statistics, summary, reference
inline constexpr std::size_t kInfoChartValues = 7;  // income, then the maintenance of buildings .. leaders
inline constexpr std::size_t kHistoryGraphs = 4;    // population, buildings, ships, known technology
inline constexpr std::size_t kHistoryTurns = 350;   // values kept per graph
inline constexpr std::size_t kInfoRacePicks = 31;   // the government, 9 stat picks, 21 abilities

// One empire the viewer may look at.
struct InfoEmpire {
    std::uint8_t empire = 0;
    std::uint8_t colour = 0;  // 0..7
    bool eliminated = false;
    std::string race{};                               // the race's name in the save
    std::array<std::int8_t, kInfoRacePicks> picks{};  // [0] government, [1..9] stat values, [10..30] abilities
    std::array<std::array<std::uint8_t, kHistoryTurns>, kHistoryGraphs> history{};
    friend bool operator==(const InfoEmpire&, const InfoEmpire&) = default;
};

// Everything the INFO screen shows.
struct InfoView {
    std::uint8_t viewer = 0;
    std::int32_t stardate = 35000;  // x 10
    std::int32_t date_shift = 0;    // what is added to every date that is shown (ViewOptions::date_shift)
    std::array<std::int32_t, kInfoChartValues> chart{};
    std::int32_t net_income = 0;
    std::size_t page = 4;                              // the page the screen opens on (kept in the save)
    std::array<bool, kHistoryGraphs> graphs{};         // the graphs that are switched on (kept in the save)
    std::array<std::int32_t, kHistoryGraphs> scale{};  // a stored value counts this much
    std::size_t history_index = 0;                     // the next write position
    std::vector<InfoEmpire> graph_empires{};           // the viewer, then every living empire it knows
    std::vector<InfoEmpire> stat_empires{};            // the same, also those it only heard of and the eliminated ones
    std::array<std::vector<ReportGroup>, kReportTabs> tabs{};  // the viewer's known technologies
    std::vector<SummaryMessage> messages{};                    // the turn summary
    friend bool operator==(const InfoView&, const InfoView&) = default;
};

// `messages` = the viewer's records of the message queue (a save holds them outside the state); `spy_word_first` as in
// summary_message.
[[nodiscard]] InfoView make_info_view(const TurnState& state, int viewer, std::span<const MessageRecord> messages = {},
                                      bool spy_word_first = false);

// The seven bars in percent of the largest value (rounded), and how many of them are not 0.
struct InfoChart {
    std::array<std::int32_t, kInfoChartValues> percent{};
    std::int32_t bars = 0;
    friend bool operator==(const InfoChart&, const InfoChart&) = default;
};
[[nodiscard]] InfoChart info_chart(const std::array<std::int32_t, kInfoChartValues>& values) noexcept;

// The time axis of the graph: eight labels `label_step` apart from `first` (stardates x 10), and how many pixels one
// turn is wide.
struct HistoryAxis {
    std::int32_t first = 35000;
    std::int32_t label_step = 5;
    std::int32_t turn_width = 10;
    friend bool operator==(const HistoryAxis&, const HistoryAxis&) = default;
};
[[nodiscard]] HistoryAxis history_axis(std::int32_t stardate) noexcept;

// The curves of the chosen graphs (their sum), one per graph empire: heights in pixels 0..250, oldest first. `limit` is
// the value at the top of the graph.
struct HistoryCurves {
    std::uint32_t limit = 25;
    std::vector<std::vector<std::uint32_t>> heights{};
    friend bool operator==(const HistoryCurves&, const HistoryCurves&) = default;
};
[[nodiscard]] HistoryCurves history_curves(const InfoView& view, const std::array<bool, kHistoryGraphs>& graphs);

}  // namespace openmoo2::sim
