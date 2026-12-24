// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The picture of one ship or of the planet in a battle, as the bottom panel of the battle screen and the window with
// all data of a ship show it (docs/re/ship-window.md "In a battle", issue #268): the ship with the outlines of its
// shield, or the planet with its defences and troops.
#include <array>
#include <memory>
#include <string>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/sim/record_table.hpp"
#include "openmoo2/sim/ship_window.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/tactical_panel.hpp"

namespace openmoo2::ui {

inline constexpr std::int32_t kPortraitSize = 98;

struct BattlePortraitArt {
    std::shared_ptr<const render::FontSet> fonts{};
    TacticalTexts texts{};
    // By the facing modulo 4: the gaps between the four sides of the shield, and the part that each side covers.
    std::array<std::shared_ptr<const render::Sprite>, 4> gaps{};
    std::array<std::array<std::shared_ptr<const render::Sprite>, 4>, 4> sides{};
};
[[nodiscard]] Expected<std::shared_ptr<const BattlePortraitArt>, std::string> load_battle_portrait_art(Assets& assets);

// Draws record `index` of `ships` with the corner of its 98 x 98 picture at `at`. `picture`: the ship as it flies, or
// the planet, which has a `garrison` (null for a ship). `speed`: the one the word for a ship that cannot move goes by
// (nothing: the stored one, as in the original).
void draw_battle_portrait(Surface& surface, const BattlePortraitArt& art, const render::Sprite& picture,
                          const sim::RecordTable& ships, int index, const sim::PlanetGarrison* garrison,
                          render::Point at, std::optional<int> speed = {});

}  // namespace openmoo2::ui
