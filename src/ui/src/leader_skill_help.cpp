// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/leader_skill_help.hpp"

#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/leader_words.hpp"
#include "openmoo2/ui/leaders_screen.hpp"

namespace openmoo2::ui {

std::vector<render::Rect> leader_skill_rects(render::Point at, std::int32_t width, std::size_t count,
                                             std::int32_t pitch) {
    std::vector<render::Rect> out;
    out.reserve(count);
    for (std::size_t k = 0; k < count; ++k) {
        // The icon of a line starts 4 pixels above its text.
        out.push_back({at.x, at.y - 4 + static_cast<std::int32_t>(k) * pitch, width, pitch});
    }
    return out;
}

Transition explain_skill(const SkillHelp& help, const std::vector<render::Rect>& rects, render::Point at,
                         const sim::LeaderRules& rules, const LeadersTexts& texts, const sim::LeaderRow& row,
                         std::size_t kind) {
    constexpr std::uint8_t kAtWork = 1;
    for (std::size_t k = 0; help.open && k < rects.size() && k < row.skills.size(); ++k) {
        const std::uint8_t skill = row.skills[k].skill;
        if (!rects[k].contains(at) || skill >= sim::kLeaderSkillCount) {
            continue;
        }
        const SkillHolder holder{.kind = kind,
                                 .level = row.level,
                                 .at_post = row.status == kAtWork && row.timer <= 0,
                                 .star = row.place,
                                 .unit = texts.money_unit};
        std::string words = skill_words(rules, skill, holder, help.language);
        auto box = help.open(texts.e_string(static_cast<std::size_t>(rules.skills[skill][4])), std::move(words));
        OPENMOO2_LOG_DEBUG("ui", "leader {}: skill {} explained, box {}", row.record, skill, box != nullptr);
        return box ? Transition::push(std::move(box)) : Transition::stay();
    }
    return Transition::stay();
}

}  // namespace openmoo2::ui
