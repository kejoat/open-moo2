// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What a leader's skill gives, in one short sentence of our own (#469, docs/re/leaders.md section 9). The numbers
// follow the rules that use the skill, not the number the original prints beside it: a few of those differ.
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/leader_rules.hpp"
#include "openmoo2/sim/leaders_screen_view.hpp"

namespace openmoo2::ui {

// The leader a skill belongs to.
struct SkillHolder {
    std::size_t kind = 1;     // 0 ship officer, 1 colony leader
    std::int32_t level = 0;   // 0..5
    bool at_post = false;     // on the ship or at the star, not on the way there
    std::string_view star{};  // a colony leader's star, in the codes of the fonts
    std::string_view unit{"BC"};
};

// Whether the skill works at the leader's post only; the others work for the empire from the day of the hire.
[[nodiscard]] bool skill_needs_post(const sim::LeaderRules& rules, std::uint8_t skill) noexcept;

// The sentence, in the codes of the fonts: "<star>: 40% more food" at the post, "At a colony: ..." or "On a ship: ..."
// while the leader has none. Empty for a number that is no skill.
[[nodiscard]] std::string skill_words(const sim::LeaderRules& rules, std::uint8_t skill, const SkillHolder& holder,
                                      Language language);

// The lines of a text broken at its blanks, each at most `width` pixels wide; a longer word stands alone.
[[nodiscard]] std::vector<std::string> card_lines(const render::FontSet& fonts, const render::TextStyle& style,
                                                  std::string_view text, std::int32_t width);

}  // namespace openmoo2::ui
