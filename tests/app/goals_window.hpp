// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the window of the goals says (key O in a campaign, #2927), for tests that read it as a player does.
#include <string>
#include <string_view>

#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/mod_page_screen.hpp"

namespace openmoo2::test {

inline constexpr std::string_view kGoalsWindow = "campaign-goals";

// Its words in the codes of the game's fonts, a line each: "- Hold 3 systems (now 1 of 3)". Empty = another window.
inline std::string goals_words(const ui::Screen* window) {
    const auto* page = dynamic_cast<const ui::ModPageScreen*>(window);
    std::string out;
    if (page == nullptr || page->name() != kGoalsWindow) {
        return out;
    }
    for (const ui::ModPagePart& part : page->page().parts) {
        out += part.text + (part.state.empty() ? "" : " (" + part.state + ")") + "\n";
    }
    return render::utf8_to_font_text(out);
}

}  // namespace openmoo2::test
