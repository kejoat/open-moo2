// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The frame and the three buttons that every page of the settings has (#902, docs/design/menus.md): Accept keeps what
// was changed, Default sets the page's values back on the screen, Cancel takes back everything since the page opened.
// Words, letters of the keys and places are here and nowhere else.
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/input.hpp"
#include "openmoo2/ui/native_look.hpp"

namespace openmoo2::ui {

// From left to right.
enum class PageButton : std::uint8_t { accept, standard, cancel };
inline constexpr std::array<PageButton, 3> kPageButtons{PageButton::accept, PageButton::standard, PageButton::cancel};

[[nodiscard]] Bilingual page_button_word(PageButton button) noexcept;
// The button whose word begins with the pressed letter (Ü = U).
[[nodiscard]] std::optional<PageButton> page_button_of_key(const InputEvent& key, Language language) noexcept;

// The page at its full height: two pieces of kMetalPieceWidth wider than the original's dialog, which is what the three
// buttons need; at 640 columns it stands clear of the picture's edges.
inline constexpr MetalPanel kPagePanel{{101, 22}, {2 * kMetalPieceWidth, kMetalPieceHeight}};
inline constexpr std::int32_t kPageScrollLeft = 396;  // the scroll bar, from the panel's left
inline constexpr std::int32_t kPageTextWidth = 370;   // of the explanation below the list

[[nodiscard]] render::Rect page_button_rect(const MetalPanel& panel, PageButton button) noexcept;
[[nodiscard]] std::vector<render::Rect> page_button_rects(const MetalPanel& panel);  // in the order of kPageButtons
void draw_page_buttons(NativePainter& painter, const MetalArt& art, const ButtonRow& buttons, Language language);

}  // namespace openmoo2::ui
