// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Where an author changes what a point of the check is about (#2491): the text, the way, the goal, not only the
// station. The pages go there; what no page can change is named with its file and line.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

#include "openmoo2/editor/chart.hpp"
#include "openmoo2/editor/chart_check.hpp"
#include "openmoo2/editor/document.hpp"

namespace openmoo2::editor {

struct Target {
    enum class Where : std::uint8_t {
        file,      // no page can change it: `file` and `line`
        campaign,  // the title of the campaign
        station,   // the station as a whole; `member` "reserved_leaders" = its row with the leader `number`
        way,       // its way `number`; with no station one of the start
        title,
        page,    // `number` of a scene or an ending, or the question of a choice
        answer,  // the words of the answer `number`
        words,   // what the player reads before a map
        who,     // who plays on a map: `number` = the player (0) or one of the opponents
        galaxy,
        texts,  // the texts of the language `member` beside those of the main one; `text_key` = one of them
        rule,   // the part of a map's goals and events at `at`, empty = all of them; `member` = its field
    };
    Where where = Where::file;
    std::string station{};
    std::size_t number = 0;
    Path at{};  // from the map on
    std::string member{}, text_key{};
    bool names = false;  // of a field with a star: its name is wrong, not which one it is
    std::string file{};
    std::uint32_t line = 0;  // as the file is saved; 0 = the whole file
};

// Whether the pages of the guide can show this map.
using Guided = std::function<bool(std::string_view station)>;

[[nodiscard]] Target target_of(const Document& document, const Chart& chart, const Guided& guided, const Point& point);

}  // namespace openmoo2::editor
