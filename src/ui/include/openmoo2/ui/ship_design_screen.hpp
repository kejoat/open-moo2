// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The ship design screen, read-only (issue #175, milestone M3), Classic presentation: what the original draws when the
// DESIGN button of the build list opens a design slot (docs/re/ship-design-screen.md): the background picture, the hull
// size list with the slot's hull highlighted, the ship picture and the hull space, the three text panels (drive and
// armour, shield and computer, the combat bonuses), the weapon table with its counts, costs and modifications, the
// special systems with their descriptions and the cost and free space read-outs. The screen changes nothing: editing
// (the size list, the count buttons, the replacement boxes, the name field, CLEAR and BUILD) is not offered; the
// buttons are drawn in the state the original shows.
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/ship_design_screen_view.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// Positions of the Classic ship design screen (640x480), the original's coordinates.
inline constexpr std::int32_t kDesignSizeListX = 118;
inline constexpr std::array<std::int32_t, 6> kDesignSizeListY{54, 70, 85, 103, 118, 133};
inline constexpr render::Point kDesignCancelAt{461, 443};
inline constexpr render::Point kDesignClearAt{374, 443};
inline constexpr render::Point kDesignBuildAt{547, 443};
inline constexpr render::Point kDesignDarkBuildAt{544, 439};  // the darkened BUILD picture (74 x 29)

// Entries of the technology name list the screen names its parts by (docs/re/rule-tables.md 2.1b).
inline constexpr std::size_t kDesignNameSpecial = 344;  // + special id
inline constexpr std::size_t kDesignNameArmour = 384;   // + armour type
inline constexpr std::size_t kDesignNameShield = 391;   // + shield type
inline constexpr std::size_t kDesignNameWeapon = 397;   // + weapon id
inline constexpr std::size_t kDesignNameComputer = 443;
inline constexpr std::size_t kDesignNameDrive = 449;
inline constexpr std::size_t kDesignNameMod = 481;           // + modifier bit: the short name
inline constexpr std::size_t kDesignNameWeaponPlural = 496;  // + weapon id

// Texts the screen needs from the player's data.
struct ShipDesignTexts {
    std::shared_ptr<const formats::StringTable> h{};
    std::shared_ptr<const std::vector<std::string>> names{};         // the technology name list
    std::shared_ptr<const std::vector<std::string>> descriptions{};  // special system descriptions by special id
    std::array<std::string, 4> arcs{};  // arc texts of arc bits 1, 2, 8 and 4 (messages 3..6)

    [[nodiscard]] std::string h_string(std::size_t number) const;
    [[nodiscard]] std::string name(std::size_t index) const;
    [[nodiscard]] std::string description(std::size_t id) const;
};

struct ShipDesignArt {
    formats::Vga6Palette base_palette{};
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};
    std::array<formats::BlendColour, formats::kFontBlendCount> blend_colours{};
    std::shared_ptr<const render::Sprite> background{};                                  // DESIGN.LBX 0
    std::array<std::array<std::shared_ptr<const render::Sprite>, 2>, 6> size_buttons{};  // 6..11, frames normal, chosen
    std::shared_ptr<const render::Sprite> plus{}, minus{}, dull_plus{}, dull_minus{};
    std::shared_ptr<const render::Sprite> dark_build{};
    std::map<std::size_t, std::shared_ptr<const render::Sprite>> ships{};  // by SHIPS.LBX entry
    std::array<std::optional<formats::PalettePart>, 8> ship_palettes{};
    std::shared_ptr<const render::FontSet> fonts{};
    ShipDesignTexts texts{};
};

// Loads the art for the slots of `views` (every view's ship picture). Errors name the archive, entry and problem.
[[nodiscard]] Expected<std::shared_ptr<const ShipDesignArt>, std::string> load_ship_design_art(
    Assets& assets, const std::vector<sim::ShipDesignView>& views);

// What changes while the screen is open (presentation state, not simulation).
struct ShipDesignState {
    std::size_t shown = 0;  // index into the views
};

// Draws the whole screen for one view (separate from the screen class so tests and the comparison with captures can
// call it).
void draw_ship_design(Surface& surface, const ShipDesignArt& art, const sim::ShipDesignView& view);

class ShipDesignScreen final : public Screen {
public:
    // `views` holds the slots to show (the viewer's design slots 0..5 in order, or one); the screen opens on `first`.
    ShipDesignScreen(std::vector<sim::ShipDesignView> views, std::shared_ptr<const ShipDesignArt> art,
                     std::size_t first = 0);

    [[nodiscard]] std::string_view name() const noexcept override { return "ship-design"; }
    [[nodiscard]] ScreenHelp help() const override {
        const sim::ShipDesignView& v = views_[state_.shown];
        return help::ship_design(v.weapons.size(), v.specials.size());
    }
    Transition handle(const InputEvent& event) override;
    void draw(Surface& surface) override;

    [[nodiscard]] const ShipDesignState& state() const noexcept { return state_; }

private:
    std::vector<sim::ShipDesignView> views_;
    std::shared_ptr<const ShipDesignArt> art_;
    ShipDesignState state_{};
};

}  // namespace openmoo2::ui
