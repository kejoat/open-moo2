// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the accessibility switches (#297, docs/design/accessibility.md "In the battles") add to the battle screens. As
// ui/access.hpp: with a switch off each function does nothing or gives back what it got, so the pictures are the
// original's. Only drawing: no rule, no random number, no time.
#include <cstddef>
#include <cstdint>
#include <optional>

#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

// The empire colour 0..7 of a side of a battle; nullopt: no empire (monsters), so no shape.
[[nodiscard]] std::optional<std::size_t> battle_side_colour(const sim::TacticalState& state, int side);

// With `signs`: the shape of the empire colour in a square of `size` pixels, in its lower left corner; `corner` the
// screen pixel of the square's top left.
void draw_battle_sign(Surface& surface, render::Point corner, std::int32_t size, std::size_t colour);
// The same at the lower left of what a picture drawn at `at` shows (a ship or a colony): beside it, not over it.
void draw_battle_sign_beside(Surface& surface, const render::Sprite& picture, render::Point at, std::size_t colour);

// ---- the radar --------------------------------------------------------------------------------------------------

// With `signs` a ship that is not the viewer's is a diagonal cross of at least 3 x 3 pixels instead of a square.
[[nodiscard]] bool radar_crossed(bool own) noexcept;
[[nodiscard]] std::int32_t radar_cross_size(std::int32_t size) noexcept;
[[nodiscard]] bool radar_cross_pixel(std::int32_t size, std::int32_t x, std::int32_t y) noexcept;
// With `calm`, where the pulse said which ship moves: four white corners round its blob at `at`, `size` pixels wide.
void draw_radar_current(Surface& surface, render::Point at, std::int32_t size);

// ---- the lists of the panel ---------------------------------------------------------------------------------------

// What the colour of a weapon's or system's line says.
enum class BattleMark : std::uint8_t {
    none,     // ready
    reaches,  // would fire at what is under the pointer: a triangle
    used,     // spent or switched off: a ring
    out,      // out of order: a cross
};
inline constexpr std::int32_t kBattleMarkSize = 5;
[[nodiscard]] bool battle_mark_pixel(BattleMark mark, std::int32_t x, std::int32_t y) noexcept;
// With `signs`: the mark, its top left at `at`, in the colour `colour` (the one of the line's text).
void draw_battle_mark(Surface& surface, render::Point at, BattleMark mark, std::uint8_t colour);
// With `line_colours`: the style of a line in blue, or in orange for what is out of order (the original's greens and
// red). `bright`: it reaches its target.
void access_battle_text(const Surface& surface, render::TextStyle& style, bool good, bool bright);

// With `signs`: the lost part of a damage bar is a thin line, not only another colour. `area`: the pixels the lost
// part covers.
void draw_lost_bar(Surface& surface, render::ClipRect area);

// ---- calm pictures ------------------------------------------------------------------------------------------------

// The share of an explosion or beam that stays with `calm`; the rest is what lies under it.
inline constexpr int kCalmFlashPercent = 55;
// Made before the flashes of a picture are drawn; `soften` weakens all that was drawn since. Off: nothing is kept and
// nothing changes.
class CalmFlashes {
public:
    explicit CalmFlashes(const Surface& surface);
    // `shown`: the palette the picture ends up with, where that is not the surface's palette of this moment.
    void soften(Surface& surface, const formats::Vga6Palette* shown = nullptr) const;

private:
    std::optional<render::Framebuffer8> before_{};
};

}  // namespace openmoo2::ui
