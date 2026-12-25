// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The tiles of a battle's bottom panel on a wide picture as the player sees them (#1015, docs/design/widescreen.md "The
// panel's tiles"): the tabs and which one is open, drawing, help. Which tiles there are says battle_tiles.hpp, what
// stands in them battle_windows.hpp and tactical_panel.hpp. Remake only; without a plan the panel is the original's.
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/comfort_features.hpp"
#include "openmoo2/sim/combat_rules.hpp"
#include "openmoo2/sim/design_rules.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/ui/battle_tiles.hpp"
#include "openmoo2/ui/help_areas.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/tactical_panel.hpp"
#include "openmoo2/ui/tactical_screen.hpp"

namespace openmoo2::ui {

// The tiles for a picture of this width with the player's settings; none in Classic, at 640 columns, or switched off.
[[nodiscard]] BattleTilePlan battle_tiles_for(std::int32_t width, const ComfortFeatures& on);

// A tab of a tile: its columns, and whether its word is the short one.
struct BattleTab {
    BattleContent what = BattleContent::ship;
    bool open = false;
    bool brief = false;
    std::int32_t from = 0;
    std::int32_t to = 0;
};
[[nodiscard]] std::vector<BattleTab> battle_tabs(const BattleTilePlace& tile, BattleContent open, Language language);

// What lies under a point, given in the original's rows of the panel: a tile, and its tab when it is on one.
struct BattleTileHit {
    const BattleTilePlace* tile = nullptr;
    std::optional<BattleContent> tab{};
};
[[nodiscard]] BattleTileHit battle_tile_at(const BattleTilePlan& plan, const BattleOpenTabs& tabs, Language language,
                                           render::Point point);

// A line that is too long for `room` columns loses letters of its name and gets "..."; the number, count or arc behind
// the name is never cut (#1019).
[[nodiscard]] std::string shortened_line(const render::FontSet& fonts, const render::TextStyle& style,
                                         std::string_view text, std::int32_t room);

// The speed left and the highest one for the corner of the own ship's picture. Empty for a planet, and for what cannot
// move: the picture has the original's red word there.
[[nodiscard]] std::string battle_speed_text(const TacticalPanel& panel, const TacticalTexts& texts);

// Everything the tiles are drawn from.
struct BattleTilesScene {
    const BattleTilePlan& plan;
    const BattleOpenTabs& tabs;
    const TacticalArt& map;
    const TacticalPanelArt& art;
    const TacticalPanel& panel;  // the ship of the panel: its picture, weapons and systems
    const sim::TacticalState& state;
    const sim::TacticalState& in_portrait;  // the state its picture shows
    const sim::CombatRules& rules;
    const sim::DesignRules* design = nullptr;
    const sim::TacticalBattle* battle = nullptr;  // for distances and numbers; null before it has begun
    int shown = -1;
    TacticalTarget target{};
    int viewer = -1;
    Language language = Language::english;
    std::size_t first_waiting = 0;  // how far the list of ships is scrolled
    std::size_t first_special = 0;  // and the one of the special systems
    std::int32_t tick = 0;
};
void draw_battle_tiles(Surface& surface, const BattleTilesScene& scene, const TacticalPortrait& portrait);
// The weapon list without its texts (the original empties it for a moment, too).
void clear_battle_weapons(Surface& surface, const BattleTilePlan& plan, const BattleOpenTabs& tabs);

// The help of the tiles, by what is open in them. `down`: rows the panel stands lower than in the original;
// `first_special`: as in BattleTilesScene.
void add_battle_tiles_help(ScreenHelp& help, const BattleTilePlan& plan, const BattleOpenTabs& tabs,
                           const std::vector<std::int16_t>& weapon_technologies,
                           const std::vector<std::int16_t>& special_technologies, std::int32_t down = 0,
                           std::size_t first_special = 0);

// What the settings add to the explanation of the row `key` when a battle on a picture of this width has no room for
// what it switches; nothing otherwise.
[[nodiscard]] std::optional<Bilingual> battle_tiles_note(std::string_view key, std::int32_t width,
                                                         const ComfortFeatures& on);

}  // namespace openmoo2::ui
