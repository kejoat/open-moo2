// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The words on the tabs of a battle's panel (#1015) and their letters. The original has painted plates for two words
// only; these are our own letters in their manner, eight rows high, so that every tab looks alike in both languages.
#include <cstdint>
#include <string_view>

#include "openmoo2/core/battle_panel.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

inline constexpr std::int32_t kTabLetterRows = 8;

// The word of a tab, written out or short; empty for a ship's picture, which has the ship's name.
[[nodiscard]] std::string_view tab_word(BattleContent what, bool brief, Language language) noexcept;
// Columns of a word of these letters, without what stands behind the last one.
[[nodiscard]] std::int32_t tab_word_columns(std::string_view word) noexcept;

// The colours of a word: the letters by rows, and the edge at their right.
struct TabLetterColours {
    std::uint8_t bright = 0;
    std::uint8_t body = 0;
    std::uint8_t edge = 0;
};
void draw_tab_word(Surface& surface, render::Point at, std::string_view word, const TabLetterColours& colours);

}  // namespace openmoo2::ui
