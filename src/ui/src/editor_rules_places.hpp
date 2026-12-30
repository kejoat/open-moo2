// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Where the parts of the page "goals and events" stand on a canvas of any size (editor_rules.hpp, #2100).
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "editor_parts.hpp"
#include "openmoo2/ui/console_frame.hpp"
#include "openmoo2/ui/editor_rules.hpp"
#include "openmoo2/ui/reading_font.hpp"

namespace openmoo2::ui::editor_rules {

inline constexpr std::size_t kAddKinds = 4, kLineButtons = 8;

// A part that is not in sight has no size.
struct Places {
    ConsoleFrame frame{};
    std::optional<ReadingFont> font{};
    std::vector<render::Rect> tabs{};  // map, list, sentence: only where one thing is shown at a time
    render::Rect map{}, time{};
    render::Rect adds_row{};
    std::array<render::Rect, kAddKinds> adds{};
    render::Rect list{};  // all goals and events, or what can be taken now
    render::Rect heading{}, close{};
    std::int32_t row_pitch = 1;
    render::Rect sentences{};
    std::array<render::Rect, kLineButtons> line_buttons{};
    render::Rect answer{};  // the question, and below it how it is answered
    render::Rect less{}, more{}, by_level{}, share{}, drop{};
    std::array<render::Rect, 3> levels{};
    render::Rect name{}, text{}, open_list{};
    std::size_t text_rows = 1;
    render::Rect status{}, repair{}, show_me{}, list_all{};
    render::Point saved{};  // the right end of the lamp's word
};

// The chosen rule in lines as wide as its place; y counts from the top of the first line.
struct Flow {
    struct Word {
        render::Point at{};
        std::string text{};
        bool by_hand = false, head = false;
    };
    struct FieldAt {
        std::size_t line = 0, piece = 0;
        render::Rect rect{};
    };
    struct Handle {
        std::size_t line = 0;
        render::Rect rect{};
        std::int32_t bottom = 0;
    };
    std::vector<Word> words{};
    std::vector<FieldAt> fields{};
    std::vector<Handle> handles{};
    std::int32_t bottom = 0;
};

// What was read and worked out last; made anew when the campaign or the place has changed.
struct Shown {
    std::uint64_t version = 0;
    bool german = false;
    std::vector<editor::Rule> rules{};
    bool read = false;
    // the rows
    std::string rows_of{};
    std::vector<MapRulesScreen::Row> rows{};
    std::vector<editor::RuleChoice> choices{};
    // the sentences
    std::string flow_of{};
    Flow flow{};
};

}  // namespace openmoo2::ui::editor_rules
