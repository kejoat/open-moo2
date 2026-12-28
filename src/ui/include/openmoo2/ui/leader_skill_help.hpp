// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Remake (#1872): a right click on a skill line of a leader tells in a box what the skill does. The offer to hire, the
// notice about a leader and the panels of the leaders screen share it; Classic sets no box and stays as before. By keys
// the lines are places of the window (Shift + Enter explains), Ctrl with the left button is a right click.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/sim/leader_rules.hpp"
#include "openmoo2/sim/leaders_screen_view.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

struct LeadersTexts;

// How the box is made and the language of its sentence; without `open` there is no help.
struct SkillHelp {
    using Open = std::function<std::unique_ptr<Screen>(std::string title, std::string text)>;
    Open open{};
    Language language = Language::english;
};

// The lines of `count` skills as draw_leader_skill_lines draws them at `at`, one rectangle each.
[[nodiscard]] std::vector<render::Rect> leader_skill_rects(render::Point at, std::int32_t width, std::size_t count,
                                                           std::int32_t pitch);

// The box for the line of `rows` under `at`: the skill's name as title and what it does (skill_words) for this leader.
// `kind` 0 ship officer, 1 colony leader. Stays when there is no help or no line there.
[[nodiscard]] Transition explain_skill(const SkillHelp& help, const std::vector<render::Rect>& rects, render::Point at,
                                       const sim::LeaderRules& rules, const LeadersTexts& texts,
                                       const sim::LeaderRow& row, std::size_t kind);

}  // namespace openmoo2::ui
