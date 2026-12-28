// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The small picture of a battle's bottom panel on the page that chooses its tiles (#1099, docs/design/menus.md): the
// panel as a battle on a picture of this width draws it, with invented ships and numbers, made smaller. It needs no
// battle. Remake only; without tiles (640 columns) there is no picture.
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/core/battle_panel.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/sim/combat_rules.hpp"
#include "openmoo2/sim/design_rules.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/battle_tiles.hpp"
#include "openmoo2/ui/live_language.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/tactical_panel.hpp"
#include "openmoo2/ui/tactical_screen.hpp"

namespace openmoo2::ui {

// The rules the invented numbers are worked out with.
struct PreviewRules {
    sim::CombatRules combat{};
    sim::TacticalRules tactical{};
    sim::DesignRules design{};
    sim::TacticalOptions battle{};  // the repairs of the game's battles
};

// Two ships that face each other and some more on both sides: enough for every tile to have something in it.
[[nodiscard]] sim::TacticalState preview_battle(const sim::CombatRules& rules, Language language);

class BattlePanelPreview {
public:
    // A content of one side, as a line of the page names it.
    struct Content {
        bool own = true;
        BattleContent what = BattleContent::ship;
        friend bool operator==(const Content&, const Content&) = default;
    };
    // `map` with the pictures of the ships of preview_battle.
    BattlePanelPreview(std::shared_ptr<const TacticalArt> map, std::shared_ptr<const TacticalPanelArt> panel,
                       std::shared_ptr<const PreviewRules> rules, Language language);

    // Where the picture of a panel `width` columns wide stands in `room`: as large as it goes, in the middle.
    [[nodiscard]] static render::Rect place(render::Rect room, std::int32_t width) noexcept;
    // The same for a tile of the plan and for the tab of one of its contents.
    [[nodiscard]] static render::Rect tile_place(render::Rect picture, std::int32_t width, const BattleTilePlace& tile);
    [[nodiscard]] std::optional<render::Rect> tab_place(render::Rect picture, std::int32_t width,
                                                        const BattleTilePlace& tile, BattleContent what) const;

    // Draws the panel with these tiles in the colours of the surface. Orange frames: the tabs that would be tiles if
    // there were room. A light frame: the tile, and the tab, of `focus`.
    void draw(Surface& surface, render::Rect room, std::int32_t width, const BattleTilePlan& plan,
              const BattlePanelTiles& wanted, std::optional<Content> focus);

    static constexpr formats::Vga6 kNoRoom{62, 38, 8}, kFocus{58, 58, 62};

private:
    void make(std::int32_t width, const BattleTilePlan& plan, render::Size size);
    void match(const formats::Vga6Palette& palette);

    std::shared_ptr<const TacticalArt> map_;
    std::shared_ptr<const TacticalPanelArt> panel_;
    std::shared_ptr<const PreviewRules> rules_;
    LiveLanguage language_;
    BattleOpenTabs tabs_{};  // the first tab of every tile is open, as in a new battle
    // What was drawn last: the plan, the small picture's colours, and these in the palette of the surface.
    BattleTilePlan plan_{};
    render::Size size_{};
    std::int32_t width_ = 0;
    std::vector<formats::Vga6> colours_{};
    std::optional<formats::Vga6Palette> palette_{};
    std::vector<std::uint8_t> pixels_{};
};

// With the pictures of the player's data; the error names what is missing.
[[nodiscard]] Expected<std::shared_ptr<BattlePanelPreview>, std::string> load_battle_panel_preview(
    Assets& assets, std::shared_ptr<const PreviewRules> rules, Language language);

}  // namespace openmoo2::ui
