// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The places of the list of mistakes and gaps (openmoo2/ui/editor_check.hpp), for its input and its drawing.
#include <cstdint>
#include <optional>

#include "editor_parts.hpp"
#include "openmoo2/ui/console_frame.hpp"
#include "openmoo2/ui/reading_font.hpp"

namespace openmoo2::ui::editor_check {

inline constexpr std::int32_t kLampRoom = 26;  // in front of a row: its sign and its lamp
inline constexpr std::int32_t kRowEdge = 3;    // above and below the words of a row

struct Places {
    ConsoleFrame frame{};
    std::optional<ReadingFont> font{};
    render::Point heading{};
    render::Point saved{};  // the right end of the lamp's word
    render::Rect list{};
    std::int32_t station = 0;  // columns of the stations beside the sentences; 0 = they stand above them
    std::int32_t words = 0;    // columns of the sentences
    render::Rect texts{};      // the way to all texts
    render::Rect status{}, repair{}, show_me{};
};

}  // namespace openmoo2::ui::editor_check
