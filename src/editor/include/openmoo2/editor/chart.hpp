// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The chart of a campaign (docs/design/campaign-editor-steps.md section 3.13, #1948): its stations, the ways between
// them and where each stands in the picture. It is read out of the document and never kept beside it. What this program
// cannot change here is still shown and marked as made by hand.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/editor/document.hpp"
#include "openmoo2/editor/storage.hpp"

namespace openmoo2::editor {

enum class StationKind : std::uint8_t {
    map,
    scene,   // pages of text ("sequence" in the file)
    choice,  // the player decides
    ending,
    unknown,  // of a newer version
};

enum class WayKind : std::uint8_t {
    start,   // of the campaign
    won,     // a map
    lost,    // the same; without a target the player tries the map again
    result,  // another result of a map, which one of its events gives
    next,    // a scene goes on
    answer,  // of a choice
};

// One way on. The ways everybody expects are there, too, when the file does not have them yet.
struct ChartWay {
    WayKind kind = WayKind::next;
    std::string name{};  // the text of an answer, the name of a result
    Words only_if{};     // its condition in plain words, empty = none
    std::string to{};    // the id of a station, "" = it leads nowhere
    Path at{};           // the link, the answer or the start; empty = not in the file yet
    // Others of its kind have conditions: whether the story needs this one, too, only the game's reader can say.
    bool spare = false;
    // Whether the story stops here.
    [[nodiscard]] bool open() const noexcept { return to.empty() && kind != WayKind::lost && !spare; }
    // A defeat that leads to a station that is not there.
    [[nodiscard]] bool broken() const noexcept { return to.empty() && kind == WayKind::lost && !at.empty(); }
};

// A place in the grid of the chart.
struct Cell {
    int column = 0, row = 0;
    friend bool operator==(const Cell&, const Cell&) = default;
    friend auto operator<=>(const Cell&, const Cell&) = default;
};

// The author's lines on the page after a map or on the card of an ending (#2929): one without a condition is the
// editor's, everything else is written by hand.
enum class OwnLines : std::uint8_t { none, one, by_hand };
[[nodiscard]] OwnLines own_lines_in(const JsonValue& station, StationKind kind);
// A number of turns or points in the file: 0 = it is not there, kAwardByHand = one for each difficulty.
inline constexpr int kAwardByHand = -1, kMostAward = 1'000'000;
[[nodiscard]] int award_number(const JsonValue* number) noexcept;

struct ChartStation {
    std::string id{}, title{};
    StationKind kind = StationKind::map;
    std::size_t node = 0;  // its number in the file
    Cell cell{};
    std::vector<ChartWay> ways{};
    std::vector<std::string> more_to{};  // where the answers lead that are too many to be shown
    std::size_t pages = 0;               // of a scene or an ending
    bool victory = true;                 // an ending
    bool play_on = true;  // a map: the player may stay on it after the victory (its own word, else the campaign's)
    // A map: something comes along into it out of an earlier one (#2488), and that not without limits. `behind_map`:
    // another map lies on a way to it, else nothing can come.
    bool brings = false, brings_part = false, behind_map = false;
    bool brings_ships = false, brings_designs = false;
    std::vector<int> reserved_leaders{};
    // Its "ships" as they were when they have just been switched off (Work::toggle_fleet). The chart is read anew after
    // every step, so the next one of any kind forgets them, and they never speak of something that is gone since. A
    // look at another map is no step (Work::show_map).
    std::optional<JsonValue> ships_off{};
    // The same of the money, the technologies and the leaders with their limits (Work::toggle_bring).
    std::optional<JsonValue> bring_off{};
    int silver_turns = 0, gold_turns = 0, points = 0;  // of a map, and of an ending (award_number)
    OwnLines own_lines = OwnLines::none;
    bool by_hand = false;  // it has parts that this page keeps as they are
};

struct Chart {
    std::vector<ChartStation> stations{};  // in the order of the file
    std::vector<ChartWay> start{};         // one, or several with conditions
    std::size_t maps = 0;
    bool play_on = true;   // what the campaign says about it, for the maps without a word of their own (#2444)
    bool ranks = false;    // it has names of its own for the ranks on the card (#2929)
    bool by_hand = false;  // the campaign has parts of its own that no page shows (a script ...)
    [[nodiscard]] const ChartStation* find(std::string_view id) const noexcept;
};

// One of the ways: of a station, or of the start of the campaign (station "").
struct WayRef {
    std::string station{};
    std::size_t way = 0;
    friend bool operator==(const WayRef&, const WayRef&) = default;
};
[[nodiscard]] const ChartWay* find_way(const Chart& chart, const WayRef& ref) noexcept;

[[nodiscard]] Chart read_chart(const Document& document);
// The ways that lead to a station.
[[nodiscard]] std::vector<WayRef> ways_to(const Chart& chart, std::string_view station);
// By station whether the story can come there.
[[nodiscard]] std::vector<bool> reached(const Chart& chart);
// Whether the way may lead to the station; else why not (a circle).
[[nodiscard]] std::optional<Words> why_not(const Chart& chart, const WayRef& way, std::string_view to);
// The station and all from which the story can come to it: no way of its own may lead there.
[[nodiscard]] std::set<std::string, std::less<>> before(const Chart& chart, std::string_view station);
// The stations in the order of the way, each after those that lead to it: for a list instead of the picture.
[[nodiscard]] std::vector<std::size_t> in_order(const Chart& chart);
// Places by the way through the story: a column for each step, what lies beside the main way below it.
[[nodiscard]] std::vector<Cell> cells_in_one_line(const Chart& chart);
// The same for a picture: a long story goes on below at the left, as text does.
[[nodiscard]] std::vector<Cell> arranged_cells(const Chart& chart);

// The texts of a station.
struct ChartText {
    Path at{};     // where the words stand; empty = there is no such text
    Path named{};  // where campaign.json names it
    std::string words{};
    Words only_if{};  // of a page that not everybody sees
};
[[nodiscard]] ChartText title_of(const Document& document, const ChartStation& station);
// The question of a choice, else page `number` of a scene or an ending.
[[nodiscard]] ChartText page_of(const Document& document, const ChartStation& station, std::size_t number = 0);
[[nodiscard]] ChartText answer_of(const Document& document, const ChartStation& station, std::size_t number);

// "a map", "eine Karte" ...
[[nodiscard]] Words kind_words(StationKind kind);

}  // namespace openmoo2::editor
