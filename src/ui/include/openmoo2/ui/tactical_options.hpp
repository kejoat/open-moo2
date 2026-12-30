// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The options panel of the tactical screen (issue #252 part 3, docs/re/tactical-combat-screen.md "Options panel").
// *Hypothesis*: the places, sizes and the order of the drawing are read from the original's code, not yet compared with
// a capture of the running original. The button of the panel slides a picture up over the map; five lamps show and flip
// the switches (missile warning, double flight speed, move boxes, shield arcs, grid), the info button closes it again
// and the self destruct button asks for the destruction of the current ship.
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

enum class TacticalSwitch : std::uint8_t { missile_warning, speed, legal_boxes, shields, grid };
inline constexpr std::size_t kTacticalSwitchCount = 5;

// The five switches of the game's settings (the original keeps them in words and in settings bytes that the next
// battle starts from).
struct TacticalSwitches {
    std::array<bool, kTacticalSwitchCount> on{};
    bool half_speed = false;  // Remake: the speed stands between off and on, its lamp is lit on one side (#2427)
    [[nodiscard]] bool operator[](TacticalSwitch s) const noexcept { return on[static_cast<std::size_t>(s)]; }
    bool& operator[](TacticalSwitch s) noexcept { return on[static_cast<std::size_t>(s)]; }
    friend bool operator==(const TacticalSwitches&, const TacticalSwitches&) = default;
};

inline constexpr std::int32_t kOptionsX = 0xF8;
inline constexpr std::int32_t kOptionsOpenY = 0x12A;    // the picture's top row when the panel is open
inline constexpr std::int32_t kOptionsClosedY = 0x1BD;  // where it starts and ends (below the panel's buttons)
inline constexpr std::int32_t kOptionsStep = 7;         // pixels per drawn page of the slide
inline constexpr std::int32_t kLampX = 0x10B;
inline constexpr std::int32_t kLampRow = 0x10;    // distance of the lamps
inline constexpr std::int32_t kLampFirst = 0x58;  // the first lamp below the picture's top row
// The click zones of the lamps: 144 x 14 pixels each, 16 apart (the original's field table, 2026-12-23).
inline constexpr std::int32_t kLampZoneX1 = 264, kLampZoneX2 = 407;
inline constexpr std::array<std::array<std::int32_t, 2>, 5> kLampZoneY{
    {{383, 396}, {399, 412}, {415, 428}, {431, 444}, {447, 460}}};
inline constexpr render::Point kOptionsInfoAt{0x12A, 0x12D};      // the button that closes the panel
inline constexpr render::Point kOptionsDestructAt{0x11B, 0x15C};  // the self destruct button
inline constexpr std::int32_t kOptionsPictureW = 170, kOptionsPictureH = 180;
inline constexpr std::int32_t kGridColour = 4;

struct TacticalOptionsArt {
    std::shared_ptr<const render::Sprite> background{};
    std::array<std::shared_ptr<const render::Sprite>, 2> lamp{};      // off, on
    std::array<std::shared_ptr<const render::Sprite>, 2> info{};      // normal, pressed
    std::array<std::shared_ptr<const render::Sprite>, 2> destruct{};  // normal, pressed
};
[[nodiscard]] Expected<std::shared_ptr<const TacticalOptionsArt>, std::string> load_tactical_options_art(
    Assets& assets);

// A larger canvas keeps the options panel in the middle of the columns and on the panel at the bottom.
[[nodiscard]] constexpr render::Point options_shift(render::Size canvas) noexcept {
    return {(canvas.w - kScreenSize.w) / 2, canvas.h - kScreenSize.h};
}

// What a click on the open panel means.
struct TacticalOptionsHit {
    enum class What : std::uint8_t { nothing, flip, info, self_destruct };
    What what = What::nothing;
    TacticalSwitch which = TacticalSwitch::missile_warning;
};

class TacticalOptionsPanel {
public:
    // The panel starts closed; `open()` and `close()` start the slide, `step()` is one drawn page of it.
    void open() noexcept { target_ = kOptionsOpenY; }
    void close() noexcept { target_ = kOptionsClosedY; }
    void step() noexcept;
    [[nodiscard]] bool shown() const noexcept { return y_ < kOptionsClosedY; }  // picture visible (also while sliding)
    [[nodiscard]] bool is_open() const noexcept { return y_ == kOptionsOpenY && target_ == kOptionsOpenY; }
    [[nodiscard]] bool sliding() const noexcept { return y_ != target_; }
    [[nodiscard]] std::int32_t y() const noexcept { return y_; }
    // The panel is open (or opening) and not on its way back.
    [[nodiscard]] bool wanted() const noexcept { return target_ == kOptionsOpenY; }
    [[nodiscard]] TacticalOptionsHit hit(render::Point at) const noexcept;  // only when fully open

    TacticalSwitches switches{};
    // How far a larger canvas moves the panel (options_shift; the screen sets it for the clicks).
    render::Point shift{};

private:
    std::int32_t y_ = kOptionsClosedY;
    std::int32_t target_ = kOptionsClosedY;
};

// The plate of the panel with its bare metal, moved by options_shift; `row`: its top row while it slides.
[[nodiscard]] constexpr render::Rect options_plate(render::Point shift, std::int32_t row = kOptionsOpenY) noexcept {
    return {kOptionsX + shift.x, row + shift.y, kOptionsPictureW, kOptionsPictureH};
}

// The panel over the finished screen: the picture at its row with the lamps, and once open the two buttons.
void draw_tactical_options(Surface& surface, const TacticalOptionsArt& art, const TacticalOptionsPanel& panel);
// The grid lines over the map (colour 4, every 20 pixels), only over this part of it: the field, where the canvas is
// larger.
void draw_tactical_grid(Surface& surface, const std::optional<render::ClipRect>& field = std::nullopt);
// The shield switch: from the middle of the selected ship the lines between its four shield arcs (colour 0x54) up to
// the edges of the map, and beside the ship the letter of each arc (docs/re/tactical-combat-screen.md "Options").
// Facing 0 looks to the right, the number grows counter-clockwise in steps of 22.5 degrees.
// `language` = Assets::language(): the Italian program has letters of its own.
void draw_tactical_arcs(Surface& surface, const render::FontSet* fonts, render::Point middle, int facing,
                        int hull_class, unsigned language = 0);

}  // namespace openmoo2::ui
