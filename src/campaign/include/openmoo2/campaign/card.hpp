// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the page after a map and the card at the end of a campaign tell (#2929, docs/design/campaign.md section 29):
// the numbers of each map with their sums, the rank, the way with the places not seen, the author's lines. Pure
// functions of the run and the campaign; points and medals are judged in run.hpp.
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/campaign/campaign.hpp"
#include "openmoo2/campaign/run.hpp"

namespace openmoo2::campaign {

// What a campaign gives at all. What no map and no ending of it can bring has no line, no column and no rank.
struct Awards {
    bool points = false;
    bool medals = false;
};
[[nodiscard]] Awards awards_of(const Campaign& campaign) noexcept;
// Whether it has a card at its end: not one that leaves no trace (S78), but for its author's test.
[[nodiscard]] bool tells_card(const Campaign& campaign) noexcept;

// How many goals were shown and how many of them reached.
void note_goals(MapNumbers& numbers, const sim::MissionState& state) noexcept;

// The numbers of map `place` of the run; all unknown where nobody has noted any.
[[nodiscard]] MapNumbers numbers_of(const Run& run, std::size_t place);
// The sum over all maps behind the player. kNotKnown as soon as one of them does not know it, or without any map.
[[nodiscard]] std::int64_t sum_of(const Run& run, Figure figure);
// The turns of all attempts together; kNotKnown as above.
[[nodiscard]] std::int64_t turns_with_failed(const Run& run);
// The leaders who served at the end of every map, by their number; none with fewer than two maps, or when one of them
// does not know it.
[[nodiscard]] std::vector<int> leaders_all_the_way(const Run& run);

// The rank of a run that stands at this ending. `name` is a text of the author; empty = the program's own name number
// `place` (0 the lowest .. 4). Nothing in a campaign without points, or below the author's first rank.
struct RankNow {
    std::size_t place = 0;
    std::string name{};
};
[[nodiscard]] std::optional<RankNow> rank_of(const Campaign& campaign, const Run& run, const Ending& ending);
// The points the goals of the maps on this way and the ending have together, before the per cent of the level: what the
// program's own ranks are measured by. Points for speed are not in it.
[[nodiscard]] std::int64_t points_to_have(const Campaign& campaign, const Run& run, const Ending& ending);
// The program's ranks begin at so many per cent of them.
inline constexpr std::array<std::int64_t, kMostRanks> kRankShares{0, 25, 50, 75, 100};

// The author's lines for this moment. `result` as in MapResult; a line without `on` fits every one but a defeat.
[[nodiscard]] std::vector<std::string> lines_now(const Campaign& campaign, const std::vector<CardLine>& lines,
                                                 const std::vector<std::int64_t>& variables, Level level,
                                                 std::string_view result);

// A place on the way through the story: a map or an ending he has come to. `other` = so many maps and endings he could
// have come to instead, and has not seen.
struct WayStop {
    std::string station{};
    std::size_t other = 0;
    friend bool operator==(const WayStop&, const WayStop&) = default;
};
struct StoryWay {
    std::vector<WayStop> stops{};
    std::size_t maps_unseen = 0, endings_unseen = 0;  // in the whole campaign, on ways his answers at the start left
};
// `seen`: the stations the player has come to on any way, those of `run` need not be among them.
[[nodiscard]] StoryWay way_through(const Campaign& campaign, const Run& run, std::span<const std::string> seen);

// ---- the part `card` of a save and of the file of a run ----
// A program from before it keeps the part and passes over it. So each line names its map, and one that fits none says
// nothing, never that the file is damaged.

// What the running map has taken so far: seconds of playing time, at the turn end `turn`.
struct Playing {
    std::int64_t turn = 0;
    std::int64_t seconds = 0;
};
[[nodiscard]] std::vector<std::string> card_lines(const Run& run, std::optional<Playing> now = std::nullopt);
// The lines of several states of one run, each once.
[[nodiscard]] std::vector<std::string> card_lines(std::span<const Run* const> runs);
// Fills Run::numbers and Run::tried of states whose other lines are read.
void read_card(std::span<const std::string> lines, std::span<Run* const> runs);
// The playing time of the running map; kNotKnown when the lines are not of this map, attempt and turn.
[[nodiscard]] std::int64_t seconds_played(std::span<const std::string> lines, const Run& run, std::int64_t turn);

}  // namespace openmoo2::campaign
