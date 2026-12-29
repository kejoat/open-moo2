// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The data of the INFO screen (graphs, tech, race statistics, turn summary) built from a turn state, read only.
#include "openmoo2/sim/info_view.hpp"

#include <algorithm>
#include <utility>

#include "economy_internal.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/sees_all.hpp"

namespace openmoo2::sim {
namespace {

// Player record fields (docs/re/info-screen.md "Where the values come from").
constexpr int kRaceName = 0x15;
constexpr int kRaceNameLength = 15;
constexpr int kEliminated = 0x24;
constexpr int kColour = 0x26;
constexpr int kIncome = 0xAE;                                                        // s16
constexpr int kNetIncome = 0xB2;                                                     // s16: what is booked
constexpr int kMaintenance = 0xB4;                                                   // s32: the sum
constexpr std::array<int, 6> kMaintenanceParts{0xB8, 0xBA, 0xBC, 0xBE, 0xC0, 0xC2};  // s16 each
constexpr int kMet = 0x584;                                                          // + empire
constexpr int kHeardOf = 0x58D;  // + empire: listed in the statistics although not met
constexpr int kPicks = 0x89F;
constexpr int kScreenState = 0xE5F;  // bits 0..3 the graphs, 4..6 the page
// The history arrays in the order of the scales: population, buildings, ships, known technology.
constexpr std::array<int, kHistoryGraphs> kHistory{0xB9B, 0xCF9, 0x8DF, 0xA3D};
constexpr std::int32_t kFirstStardate = 35000;
constexpr std::uint32_t kGraphHeight = 250;
constexpr std::size_t kSmoothingPasses = 10;

// One empire's name, colour, picks and history rows.
InfoEmpire empire_of(const TurnState& ts, int p) {
    InfoEmpire e;
    e.empire = static_cast<std::uint8_t>(p);
    e.colour = empire_colour(ts.players.u8(p, kColour));
    e.eliminated = ts.players.u8(p, kEliminated) != 0;
    for (int k = 0; k < kRaceNameLength; ++k) {
        const auto c = static_cast<char>(ts.players.u8(p, kRaceName + k));
        if (c == 0) {
            break;
        }
        e.race.push_back(c);
    }
    for (std::size_t k = 0; k < e.picks.size(); ++k) {
        e.picks[k] = static_cast<std::int8_t>(ts.players.i8(p, kPicks + static_cast<int>(k)));
    }
    for (std::size_t g = 0; g < kHistoryGraphs; ++g) {
        for (std::size_t t = 0; t < kHistoryTurns; ++t) {
            e.history[g][t] = static_cast<std::uint8_t>(ts.players.u8(p, kHistory[g] + static_cast<int>(t)));
        }
    }
    return e;
}

// One pass of the original's smoothing: every value is averaged with the next two; the result replaces the next one.
void smooth(std::vector<std::uint32_t>& v) noexcept {
    for (std::size_t i = 0; i + 1 < v.size(); ++i) {
        const std::uint32_t after = i + 2 < v.size() ? v[i + 2] : v[i];
        v[i + 1] = (v[i] + v[i + 1] + after) / 3;
    }
}

// The top of the graph's value axis for the highest value.
std::uint32_t graph_limit(std::uint32_t highest) noexcept {
    for (const std::uint32_t limit : {25U, 50U, 100U, 250U, 500U, 1000U}) {
        if (highest < limit) {
            return limit;
        }
    }
    std::uint32_t limit = 2000;
    while (highest >= limit) {
        limit += 2000;
    }
    return limit;
}

}  // namespace

// Collects everything the screen shows for one viewer.
InfoView make_info_view(const TurnState& state, int viewer, std::span<const MessageRecord> messages,
                        bool spy_word_first) {
    InfoView view;
    const int count = std::clamp(state.num_players, 0, layout_of(state.players).slots);
    view.stardate = static_cast<std::int32_t>(state.stardate);
    view.history_index = state.history_index % kHistoryTurns;
    for (std::size_t g = 0; g < kHistoryGraphs; ++g) {
        view.scale[g] = state.history_scale[g];
    }
    if (viewer < 0 || viewer >= count) {
        return view;
    }
    const RecordTable& players = state.players;
    view.viewer = static_cast<std::uint8_t>(viewer);
    view.chart[0] = players.i16(viewer, kIncome);
    for (std::size_t k = 0; k < kMaintenanceParts.size(); ++k) {
        view.chart[k + 1] = players.i16(viewer, kMaintenanceParts[k]);
    }
    // With the longer tables the booked net stops at the end of its field; show what is booked (#1764).
    view.net_income = econ::longer_table(state.ships)
                          ? players.i16(viewer, kNetIncome)
                          : players.i16(viewer, kIncome) - static_cast<std::int32_t>(players.u32(viewer, kMaintenance));
    const auto kept = static_cast<unsigned>(players.u8(viewer, kScreenState));
    view.page = std::min<std::size_t>((kept >> 4U) & 7U, kInfoPages - 1);
    for (std::size_t g = 0; g < kHistoryGraphs; ++g) {
        view.graphs[g] = ((kept >> g) & 1U) != 0;
    }

    // The order of the lists: the viewer, the met empires, (statistics only) those it only heard of, then what an
    // all-seeing empire sees; the statistics add the eliminated ones.
    const bool sees_all = empire_sees_all(players.record(viewer));
    const auto alive = [&](int p) { return players.u8(p, kEliminated) == 0; };
    const auto met = [&](int p) { return players.u8_of(viewer, kMet, p) != 0; };
    const auto heard = [&](int p) { return players.u8_of(viewer, kHeardOf, p) != 0; };
    std::vector<int> graph{viewer};
    std::vector<int> stats{viewer};
    const auto add = [](std::vector<int>& list, int p) {
        if (std::ranges::find(list, p) == list.end()) {
            list.push_back(p);
        }
    };
    for (int p = 0; p < count; ++p) {
        if (alive(p) && met(p)) {
            add(graph, p);
            add(stats, p);
        }
    }
    for (int p = 0; p < count; ++p) {
        if (alive(p) && !met(p) && heard(p)) {
            add(stats, p);
        }
    }
    for (int p = 0; p < count; ++p) {
        if (sees_all && alive(p)) {
            add(graph, p);
        }
        if (sees_all || !alive(p)) {
            add(stats, p);
        }
    }
    for (const int p : graph) {
        view.graph_empires.push_back(empire_of(state, p));
    }
    for (const int p : stats) {
        view.stat_empires.push_back(empire_of(state, p));
    }
    for (std::size_t t = 0; t < view.tabs.size(); ++t) {
        view.tabs[t] = report_tab(players, viewer, static_cast<int>(t));
    }
    for (const MessageRecord& record : messages) {
        view.messages.push_back(summary_message(state, viewer, record, spy_word_first));
    }
    OPENMOO2_LOG_TRACE("sim", "info view: empire {}: {} graph empires, {} listed, {} messages", viewer,
                       view.graph_empires.size(), view.stat_empires.size(), view.messages.size());
    return view;
}

// The cost chart's bars as percent of the largest one.
InfoChart info_chart(const std::array<std::int32_t, kInfoChartValues>& values) noexcept {
    InfoChart out;
    const std::int32_t highest = *std::ranges::max_element(values);
    if (highest <= 0) {
        return out;
    }
    for (std::size_t k = 0; k < values.size(); ++k) {
        out.percent[k] = (values[k] * 1000 / highest + 5) / 10;
        out.bars += out.percent[k] != 0 ? 1 : 0;
    }
    return out;
}

// Labels and steps of the time axis; after the history is full the window rolls.
HistoryAxis history_axis(std::int32_t stardate) noexcept {
    const std::int32_t turns = stardate - kFirstStardate;
    if (turns <= 35) {
        return {kFirstStardate, 5, 10};
    }
    if (turns <= 70) {
        return {kFirstStardate, 10, 5};
    }
    if (turns <= 175) {
        return {kFirstStardate, 25, 2};
    }
    const bool rolls = turns > static_cast<std::int32_t>(kHistoryTurns);
    return {rolls ? (stardate - 345) / 10 * 10 : kFirstStardate, 50, 1};
}

// The curves: chosen graphs added, smoothed and scaled to the axis.
HistoryCurves history_curves(const InfoView& view, const std::array<bool, kHistoryGraphs>& graphs) {
    HistoryCurves out;
    const std::int32_t turns = view.stardate - kFirstStardate;
    const bool rolls = turns > static_cast<std::int32_t>(kHistoryTurns);
    const std::size_t count = rolls ? kHistoryTurns : static_cast<std::size_t>(std::max(turns, 0));
    const std::size_t start = rolls ? view.history_index : 0;
    std::uint32_t highest = 0;
    for (const InfoEmpire& empire : view.graph_empires) {
        std::vector<std::uint32_t> v(count, 0);
        for (std::size_t i = 0; i < count; ++i) {
            for (std::size_t g = 0; g < kHistoryGraphs; ++g) {
                if (graphs[g]) {
                    v[i] += static_cast<std::uint32_t>(empire.history[g][(start + i) % kHistoryTurns]) *
                            static_cast<std::uint32_t>(view.scale[g]);
                }
            }
        }
        for (std::size_t pass = 0; pass < kSmoothingPasses; ++pass) {
            smooth(v);
        }
        for (const std::uint32_t value : v) {
            highest = std::max(highest, value);
        }
        out.heights.push_back(std::move(v));
    }
    out.limit = graph_limit(highest);
    // In 64 bits: with the largest scales a save can hold both products pass 32 bits (#2297).
    const std::uint64_t divisor = std::uint64_t{out.limit} * 100 / kGraphHeight;
    for (std::vector<std::uint32_t>& curve : out.heights) {
        for (std::uint32_t& value : curve) {
            value = static_cast<std::uint32_t>(std::uint64_t{value} * 100 / divisor);
        }
    }
    return out;
}

}  // namespace openmoo2::sim
