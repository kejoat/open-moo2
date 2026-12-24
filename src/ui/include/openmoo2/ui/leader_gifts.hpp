// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What a leader on offer brings along (#704, docs/design/ui-screens.md "Leaders screen"), Remake only: the words in the
// game's font and their places below the skills of a panel or on the card.
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/leaders_screen_view.hpp"
#include "openmoo2/ui/leaders_screen.hpp"

namespace openmoo2::ui {

// "(known)" behind a technology the empire has already.
[[nodiscard]] std::string leader_gift_known(Language language);

struct GiftWord {
    std::string text{};
    bool known = false;  // nothing new for the empire
    friend bool operator==(const GiftWord&, const GiftWord&) = default;
};
struct GiftWords {
    std::string label{};  // "Brings"
    std::vector<GiftWord> words{};
};
// One entry per technology or government, by the names of the player's data; none without them.
[[nodiscard]] GiftWords gift_words(const LeadersTexts& texts, const sim::LeaderGifts& gifts, Language language);

struct GiftPiece {
    std::int32_t x = 0;
    std::int32_t line = 0;
    std::string text{};
    bool label = false;
    bool known = false;
};
struct GiftPlaces {
    std::vector<GiftPiece> pieces{};
    std::size_t font = 2;
    std::int32_t line_pitch = 0;
    std::int32_t skill_pitch = kLeaderSkillPitch;  // the skill lines above stand this far apart
    [[nodiscard]] std::int32_t lines() const noexcept { return pieces.empty() ? 0 : pieces.back().line + 1; }
};
// The largest font whose lines fit, with `skills` skill lines above them, into `room` rows of `width` columns. A name
// is never broken. The skill lines move together only when nothing fits otherwise.
[[nodiscard]] GiftPlaces place_gifts(const render::FontSet& fonts, const GiftWords& gifts, std::int32_t width,
                                     std::int32_t room, std::int32_t skills);

}  // namespace openmoo2::ui
