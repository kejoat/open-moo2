// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/battle_access.hpp"

#include <array>
#include <cstdlib>
#include <vector>

#include "openmoo2/render/blend.hpp"
#include "openmoo2/ui/access.hpp"

namespace openmoo2::ui {
namespace {

constexpr int kEmpires = 8;
constexpr int kColourByte = 0x26;  // player record, as the battle's pictures

// One row per line, bit 4 = the left column: triangle to the right, ring, diagonal cross.
constexpr std::array<std::array<std::uint8_t, kBattleMarkSize>, 3> kMarks{{
    {0x10, 0x1C, 0x1F, 0x1C, 0x10},
    {0x0E, 0x11, 0x11, 0x11, 0x0E},
    {0x11, 0x0A, 0x04, 0x0A, 0x11},
}};

void put_clipped(Surface& surface, render::Point at, std::uint8_t colour) {
    const render::ClipRect area = surface.clip() ? *surface.clip() : whole_surface(surface);
    if (at.x >= area.x1 && at.x <= area.x2 && at.y >= area.y1 && at.y <= area.y2) {
        surface.pixels().put(at, colour);
    }
}

}  // namespace

std::optional<std::size_t> battle_side_colour(const sim::TacticalState& state, int side) {
    const sim::RecordTable& players = state.combat.players;
    if (side < 0 || side >= kEmpires || side >= players.count()) {
        return std::nullopt;
    }
    return static_cast<std::size_t>(players.u8(side, kColourByte) & 7);
}

void draw_battle_sign(Surface& surface, render::Point corner, std::int32_t size, std::size_t colour) {
    constexpr std::int32_t kHalf = kSignBox / 2;
    draw_empire_sign(surface, {corner.x + kHalf, corner.y + size - 1 - kHalf}, colour);
}

void draw_battle_sign_beside(Surface& surface, const render::Sprite& picture, render::Point at, std::size_t colour) {
    if (!access_look().signs || picture.coding != render::Sprite::Coding::raw) {
        return;
    }
    std::int32_t left = picture.size.w, bottom = -1;
    for (std::int32_t y = 0; y < picture.size.h; ++y) {
        for (std::int32_t x = 0; x < picture.size.w; ++x) {
            if (picture.bytes[static_cast<std::size_t>(y) * static_cast<std::size_t>(picture.size.w) +
                              static_cast<std::size_t>(x)] != 0) {
                left = std::min(left, x);
                bottom = y;
            }
        }
    }
    if (bottom < 0) {
        return;
    }
    // The corner of the rim lies two pixels inside the corner of the picture's frame, where a ship is round.
    constexpr std::int32_t kOut = 2;
    draw_empire_sign(surface, {at.x + left - kOut, at.y + bottom + kOut}, colour);
}

bool radar_crossed(bool own) noexcept {
    return access_look().signs && !own;
}

std::int32_t radar_cross_size(std::int32_t size) noexcept {
    return std::max(size, 3);
}

bool radar_cross_pixel(std::int32_t size, std::int32_t x, std::int32_t y) noexcept {
    return x >= 0 && y >= 0 && x < size && y < size && (x == y || x + y == size - 1);
}

void draw_radar_current(Surface& surface, render::Point at, std::int32_t size) {
    if (!access_look().calm) {
        return;
    }
    const std::uint8_t white = render::closest_colour(surface.palette(), 63, 63, 63);
    const std::int32_t far = size + 1;
    for (const std::int32_t x : {-2, far}) {
        for (const std::int32_t y : {-2, far}) {
            const std::int32_t in_x = x < 0 ? 1 : -1, in_y = y < 0 ? 1 : -1;
            put_clipped(surface, {at.x + x, at.y + y}, white);
            put_clipped(surface, {at.x + x + in_x, at.y + y}, white);
            put_clipped(surface, {at.x + x, at.y + y + in_y}, white);
        }
    }
}

bool battle_mark_pixel(BattleMark mark, std::int32_t x, std::int32_t y) noexcept {
    if (mark == BattleMark::none || x < 0 || y < 0 || x >= kBattleMarkSize || y >= kBattleMarkSize) {
        return false;
    }
    const auto& rows = kMarks[static_cast<std::size_t>(mark) - 1];
    return ((rows[static_cast<std::size_t>(y)] >> (kBattleMarkSize - 1 - x)) & 1) != 0;
}

void draw_battle_mark(Surface& surface, render::Point at, BattleMark mark, std::uint8_t colour) {
    if (!access_look().signs) {
        return;
    }
    for (std::int32_t y = 0; y < kBattleMarkSize; ++y) {
        for (std::int32_t x = 0; x < kBattleMarkSize; ++x) {
            if (battle_mark_pixel(mark, x, y)) {
                put_clipped(surface, {at.x + x, at.y + y}, colour);
            }
        }
    }
}

void access_battle_text(const Surface& surface, render::TextStyle& style, bool good, bool bright) {
    if (!access_look().line_colours) {
        return;
    }
    const std::uint8_t first = access_shade(surface, good, bright ? 3 : 1, style.colours[0]);
    const std::uint8_t rest = access_shade(surface, good, bright ? 3 : 2, style.colours[1]);
    style.colours.fill(rest);
    style.colours[0] = first;
}

void draw_lost_bar(Surface& surface, render::ClipRect area) {
    if (!access_look().signs) {
        return;
    }
    const std::int32_t middle = (area.y1 + area.y2) / 2;
    for (std::int32_t y = area.y1; y <= area.y2; ++y) {
        if (y == middle) {
            continue;
        }
        for (std::int32_t x = area.x1; x <= area.x2; ++x) {
            put_clipped(surface, {x, y}, 0);
        }
    }
}

CalmFlashes::CalmFlashes(const Surface& surface) {
    if (access_look().calm) {
        before_ = surface.pixels();
    }
}

void CalmFlashes::soften(Surface& surface) const {
    if (!before_ || before_->size().w != surface.width()) {
        return;
    }
    const formats::Vga6Palette& palette = surface.palette();
    // The mix of two colours is searched once: a flash repeats few pairs many times.
    std::vector<std::int16_t> mixed(256 * 256, -1);
    const auto old = before_->pixels();
    const auto now = surface.pixels().pixels();
    const auto mix = [](int a, int b) { return (a * kCalmFlashPercent + b * (100 - kCalmFlashPercent) + 50) / 100; };
    for (std::size_t i = 0; i < now.size() && i < old.size(); ++i) {
        if (now[i] == old[i]) {
            continue;
        }
        std::int16_t& slot = mixed[static_cast<std::size_t>(now[i]) * 256 + old[i]];
        if (slot < 0) {
            const formats::Vga6& a = palette[now[i]];
            const formats::Vga6& b = palette[old[i]];
            slot = render::closest_colour(palette, mix(a.r, b.r), mix(a.g, b.g), mix(a.b, b.b));
        }
        now[i] = static_cast<std::uint8_t>(slot);
    }
}

}  // namespace openmoo2::ui
