// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The fleets screen, read-only (issue #153, milestone M3), Classic presentation: what the original draws, in its order
// (docs/re/fleets-screen.md): the background picture, the small star map with the fleet icons, the grid of the ships of
// one fleet (four columns, five rows, a scroll bar for more), the buttons in their lit or dimmed state and the
// ship-colour palette. The screen changes nothing: the original's ship orders (relocate, scrap, merging) are not
// offered; the pointer, the selection of ships and the scroll bar work as in the original.
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/sim/fleets_view.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// Positions of the Classic fleets screen (640x480), the original's coordinates.
inline constexpr render::Rect kFleetsMapBox{15, 52, 305, 182};  // the small star map (the stars are clipped to it)
inline constexpr std::int32_t kFleetsGridColumns = 4;
inline constexpr std::int32_t kFleetsGridRows = 5;
inline constexpr std::int32_t kFleetsCellLeft = 347;  // top-left of the first grid cell
inline constexpr std::int32_t kFleetsCellTop = 53;
inline constexpr std::int32_t kFleetsCellStepX = 62;
inline constexpr std::int32_t kFleetsCellStepY = 60;
inline constexpr std::int32_t kFleetsCellSize = 57;  // a ship picture is centred in a 57 x 57 cell
inline constexpr render::Point kFleetsAllAt{348, 380};
inline constexpr render::Point kFleetsRelocateAt{441, 380};
inline constexpr render::Point kFleetsScrapAt{549, 380};
inline constexpr render::Point kFleetsLeadersAt{342, 430};
inline constexpr render::Point kFleetsReturnAt{556, 430};
inline constexpr render::Point kFleetsSupportAt{425, 435};
inline constexpr render::Point kFleetsCombatAt{487, 435};
inline constexpr render::Point kFleetsUpAt{606, 59};
inline constexpr render::Point kFleetsDownAt{605, 325};
inline constexpr render::Point kFleetsThumbAt{605, 86};
inline constexpr render::Point kFleetsPrevAt{19, 249};
inline constexpr render::Point kFleetsNextAt{283, 249};
inline constexpr std::size_t kFleetsSmallPictures = 15;  // fleet icon pictures: colours 0..7, owner 8, monsters 9..14
inline constexpr std::size_t kFleetsSmallFrames = 11;

// Where the small star map sits and how it scales: the fleets screen and the leaders screen's ship page draw the same
// icons on maps of their own size (the divisors are 506000 / width and 400000 / height, docs/re/fleets-screen.md).
struct FleetsMapLayout {
    render::Rect box{};
    std::int32_t divisor_x = 0;
    std::int32_t divisor_y = 0;
};
inline constexpr FleetsMapLayout kFleetsMapLayout{kFleetsMapBox, 506000 / 305, 400000 / 182};

struct FleetsArt {
    formats::Vga6Palette base_palette{};  // FONTS.LBX palette 0
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};
    std::array<formats::BlendColour, formats::kFontBlendCount> blend_colours{};
    std::shared_ptr<const render::Sprite> background{};
    std::shared_ptr<const render::Sprite> dim_all{}, dim_scrap{}, dim_leaders{};
    std::shared_ptr<const render::Sprite> support{}, combat{};  // the "on" frames
    std::shared_ptr<const render::Sprite> scanned_box{}, selected_box{};
    std::shared_ptr<const render::Sprite> thumb{};
    std::array<std::shared_ptr<const render::Sprite>, 11> map_stars{};  // 5 x 5 markers by class
    // [picture][frame] of the small fleet icons.
    std::array<std::array<std::shared_ptr<const render::Sprite>, kFleetsSmallFrames>, kFleetsSmallPictures>
        small_icons{};
    // Ship pictures by SHIPS.LBX entry (colour block x 50 + picture) and the palette part of each colour block.
    std::map<std::size_t, std::shared_ptr<const render::Sprite>> ships{};
    std::array<std::optional<formats::PalettePart>, 8> ship_palettes{};
};

// Loads the art for `view`. Errors name the archive, the entry and the problem.
[[nodiscard]] Expected<std::shared_ptr<const FleetsArt>, std::string> load_fleets_art(Assets& assets,
                                                                                      const sim::FleetsView& view);

// What changes while the screen is open (presentation state, not simulation).
struct FleetsState {
    std::int32_t icon = -1;         // the fleet icon whose ships the grid shows, -1 none
    std::int32_t first_row = 0;     // first visible grid row
    std::int32_t hover_ship = -1;   // index of the ship the pointer was on last (the original keeps it), -1 none
    std::vector<bool> selected{};   // per ship of the shown fleet
    std::uint32_t flash_frame = 0;  // frame of the shown fleet's blinking icon on the map
};

// The state on entering: the first own fleet shown, scrolled to the top, nothing selected.
[[nodiscard]] FleetsState fleets_initial_state(const sim::FleetsView& view);

// The map position of a star's marker centre.
[[nodiscard]] render::Point fleets_star_at(const sim::FleetsView& view, std::size_t index);
// The top-left corner of the small icon of fleet `icon` on the map (docs/re/fleets-screen.md "Small icons").
[[nodiscard]] render::Point fleets_icon_at(const sim::FleetsView& view, const FleetsArt& art, std::size_t icon,
                                           const FleetsMapLayout& layout = kFleetsMapLayout);

// The fleet icons of the small map, the last of the list first, then the icon of fleet `shown` (-1 none) again in the
// frame `flash_frame` (it blinks).
void fleets_draw_small_icons(Surface& surface, const FleetsArt& art, const sim::FleetsView& view,
                             const FleetsMapLayout& layout, std::int32_t shown, std::uint32_t flash_frame,
                             bool icons_first = true);

// One ship picture centred in the grid cell whose top-left corner is `cell`.
void fleets_draw_ship(Surface& surface, const FleetsArt& art, const sim::FleetsShip& ship, render::Point cell);

// The palette part of the shown fleet's colour (a viewer's own fleet; colours 192..239).
void fleets_apply_ship_palette(Surface& surface, const FleetsArt& art, const sim::FleetsView& view, std::int32_t icon);

void draw_fleets(Surface& surface, const FleetsArt& art, const sim::FleetsView& view, const FleetsState& state);

class FleetsScreen final : public Screen {
public:
    FleetsScreen(sim::FleetsView view, std::shared_ptr<const FleetsArt> art);

    [[nodiscard]] std::string_view name() const noexcept override { return "fleets"; }
    [[nodiscard]] ScreenHelp help() const override;
    Transition handle(const InputEvent& event) override;
    Transition tick() override;
    void draw(Surface& surface) override;

    [[nodiscard]] const FleetsState& state() const noexcept { return state_; }

private:
    sim::FleetsView view_;
    std::shared_ptr<const FleetsArt> art_;
    FleetsState state_{};
};

}  // namespace openmoo2::ui
