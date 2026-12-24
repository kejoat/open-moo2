// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/page_buttons.hpp"

#include <algorithm>
#include <string_view>

#include "openmoo2/ui/menu_letters.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::int32_t kWidth = 116;
constexpr std::int32_t kPitch = 140;  // from the middle of a button to that of the next

}  // namespace

Bilingual page_button_word(PageButton button) noexcept {
    switch (button) {
        case PageButton::accept:
            return {"Accept", "Übernehmen"};
        case PageButton::standard:
            return {"Default", "Standard"};
        case PageButton::cancel:
            return menu_word(MenuWord::cancel);  // the same word as on the options screen
    }
    return {};
}

std::optional<PageButton> page_button_of_key(const InputEvent& key, Language language) noexcept {
    if (key.key != Key::character || key.ctrl || key.alt) {
        return std::nullopt;
    }
    const auto at = std::ranges::find_if(kPageButtons, [&](PageButton button) {
        const std::string_view word = page_button_word(button).in(language);
        const char first = word.starts_with("Ü") ? 'U' : word.front();
        return key.character == static_cast<char>(first - 'A' + 'a');
    });
    return at == kPageButtons.end() ? std::nullopt : std::optional{*at};
}

render::Rect page_button_rect(const MetalPanel& panel, PageButton button) noexcept {
    return panel.button(panel.rect().w / 2 + (static_cast<std::int32_t>(button) - 1) * kPitch, kWidth);
}

std::vector<render::Rect> page_button_rects(const MetalPanel& panel) {
    std::vector<render::Rect> out;
    for (const PageButton button : kPageButtons) {
        out.push_back(page_button_rect(panel, button));
    }
    return out;
}

void draw_page_buttons(NativePainter& painter, const MetalArt& art, const ButtonRow& buttons, Language language) {
    for (std::size_t i = 0; i < kPageButtons.size(); ++i) {
        draw_socket(painter, art, buttons.rect(i));
        draw_button(painter, art.button, buttons.rect(i), page_button_word(kPageButtons[i]).in(language),
                    buttons.held() == i, buttons.enabled(i));
    }
}

}  // namespace openmoo2::ui
