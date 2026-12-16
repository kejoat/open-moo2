// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The tactical combat screen, read-only start state (issue #185, docs/re/tactical-combat-screen.md): the three
// parallax layers of the space background, the planet, the ships with their facing and engine animation, the ring round
// the selected ship, the pointer's cell box and the bottom panel (frame, buttons, the scan-line fills). The texts of
// the panel (ship name, weapon list, systems list), the portrait and the radar are not drawn; no order can be given.
//
// The battle comes from a "set-up" (TacticalSetup): the original's combat records as far as the screen reads them. A
// text file describes one (parse_tactical_setup; format in the RE doc); later the campaign layer will fill it from a
// save and the combat set-up code.
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// The map is a grid of 20 x 20 pixel cells; the screen shows 32 x 18 of them above the 129 pixel panel.
inline constexpr std::int32_t kTacticalCell = 20;
inline constexpr std::int32_t kTacticalViewCells = 32;
inline constexpr std::int32_t kTacticalViewRows = 18;
inline constexpr std::int32_t kTacticalMaxViewX = 49;  // the view's top-left cell never passes these
inline constexpr std::int32_t kTacticalMaxViewY = 50;
inline constexpr render::ClipRect kTacticalMapClip{0, 0, 639, 350};
inline constexpr render::Point kTacticalPanelAt{0, 351};
inline constexpr std::int32_t kTacticalLayerCount = 3;

// One combat record as the screen reads it (the original's 0x139-byte record, slot 0 = the planet / colony slot).
struct TacticalShip {
    std::int32_t slot = 0;
    std::int32_t owner = 0;   // side; the human viewer's side is TacticalSetup::viewer
    std::int32_t colour = 0;  // the owner's empire colour 0..7: the ship picture block (CMBTSHP.LBX, 45 entries each)
    std::int32_t x = 0;       // grid cell
    std::int32_t y = 0;
    std::int32_t facing = 0;   // 0..16 in steps of 22.5 degrees, 0 = to the right
    std::int32_t hull = 0;     // hull class 0..5 (slot 0: 3)
    std::int32_t picture = 0;  // design picture number inside the colour block
    bool removed = false;      // destroyed or retreated: not drawn
    friend bool operator==(const TacticalShip&, const TacticalShip&) = default;
};

struct TacticalSetup {
    std::int32_t viewer = 0;    // the human side
    std::int32_t attacker = 0;  // the attacking side (its ships use colours 32..63, the others 96..127)
    std::int32_t view_x = 0;    // the view's top-left cell
    std::int32_t view_y = 0;
    // Draw offsets of the three background layers (nebula or space, stars, small stars). Without a `layers` line they
    // are the values the original has right after it centred the view: view * (20, 80, 160) wrapped to the picture.
    std::array<std::int32_t, 2 * kTacticalLayerCount> layers{};
    bool layers_given = false;
    std::int32_t tick = 0;       // the screen's frame counter: engine animation and the ring's frame
    bool nebula = false;         // the battle is inside a nebula: the opaque nebula picture is the first layer
    std::int32_t selected = -1;  // slot of the selected ship, -1 none
    std::int32_t hover_x = -1;   // grid cell under the pointer (-1: none): the pointer's box
    std::int32_t hover_y = -1;
    std::int32_t planet_type = -1;  // CMBTPLNT.LBX picture block of the planet slot, -1 = no planet picture
    std::int32_t planet_size = 0;   // size 0..4 inside the block
    std::vector<TacticalShip> ships{};
};

// The layer offsets after the original centred the view on (view_x, view_y) (docs/re/tactical-combat-screen.md,
// *verified* in two battles at the start; after the player scrolled they depend on the history).
[[nodiscard]] std::array<std::int32_t, 2 * kTacticalLayerCount> tactical_default_layers(std::int32_t view_x,
                                                                                        std::int32_t view_y);
// Where a ship's 59 x 60 picture lies relative to its cell's top-left corner: by hull class and facing quarter.
[[nodiscard]] render::Point tactical_ship_offset(std::int32_t hull, std::int32_t facing);
// The frame of a ship's picture (4 animation frames per facing step) and its mirroring.
struct TacticalFacing {
    std::int32_t step = 0;  // picture facing step 0..4
    bool flip_x = false;
    bool flip_y = false;
    std::int32_t quarter = 0;
};
[[nodiscard]] TacticalFacing tactical_facing(std::int32_t facing);
// The engine animation frame 1, 2, 3, 2 of a ship by the screen tick and its slot.
[[nodiscard]] std::int32_t tactical_engine_frame(std::int32_t tick, std::int32_t slot);

// Reads a set-up text (docs/re/tactical-combat-screen.md "Set-up file"). Errors name the line.
[[nodiscard]] Expected<TacticalSetup, std::string> parse_tactical_setup(std::string_view text);
[[nodiscard]] std::string format_tactical_setup(const TacticalSetup& setup);

struct TacticalArt {
    formats::Vga6Palette palette{};  // FONTS.LBX palette 0 with the combat palette on top, the ship colours applied
    std::shared_ptr<const formats::PaletteEntry> pointer_images{};
    std::array<std::shared_ptr<const render::Sprite>, kTacticalLayerCount> layers{};
    std::shared_ptr<const render::Sprite> panel{};
    std::shared_ptr<const render::Sprite> planet{};
    std::array<std::array<std::shared_ptr<const render::Sprite>, 4>, 3> rings{};  // [size][frame]
    // Ship pictures by (colour, picture, step, animation frame, flip x, flip y, defender), made once. A defender's
    // picture uses the colours 96..127 instead of 32..63.
    std::map<std::array<std::int32_t, 7>, std::shared_ptr<const render::Sprite>> ships{};
};

[[nodiscard]] Expected<std::shared_ptr<const TacticalArt>, std::string> load_tactical_art(Assets& assets,
                                                                                          const TacticalSetup& setup);

// Draws the whole screen.
void draw_tactical(Surface& surface, const TacticalArt& art, const TacticalSetup& setup);

class TacticalScreen final : public Screen {
public:
    TacticalScreen(TacticalSetup setup, std::shared_ptr<const TacticalArt> art);

    [[nodiscard]] std::string_view name() const noexcept override { return "tactical"; }
    Transition handle(const InputEvent& event) override;
    Transition tick() override;
    void draw(Surface& surface) override;

    [[nodiscard]] const TacticalSetup& setup() const noexcept { return setup_; }

private:
    TacticalSetup setup_;
    std::shared_ptr<const TacticalArt> art_;
};

}  // namespace openmoo2::ui
