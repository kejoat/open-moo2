// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The places of the table of all texts (openmoo2/ui/editor_texts.hpp), for its input and its drawing.
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "editor_parts.hpp"
#include "openmoo2/ui/console_frame.hpp"
#include "openmoo2/ui/reading_font.hpp"

namespace openmoo2::ui::editor_texts {

struct Places {
    ConsoleFrame frame{};
    std::optional<ReadingFont> font{};
    render::Point heading{};
    render::Point saved{};  // the right end of the lamp's word
    render::Rect other{};   // the button with the second language, where there are several
    render::Rect list{};
    std::int32_t row = 1;                   // height of a row
    std::array<std::int32_t, 3> columns{};  // where the place, the main and the other language begin
    std::array<std::int32_t, 3> widths{};
    std::array<render::Rect, 2> labels{}, fields{};  // the main language, the other one
    std::size_t field_rows = 1;
    render::Rect begin{};  // the button in the place of the second field
    render::Rect status{}, write{}, take{};
};

}  // namespace openmoo2::ui::editor_texts
