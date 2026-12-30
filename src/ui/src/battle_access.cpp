// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/battle_access.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <limits>
#include <vector>

#include "openmoo2/render/blend.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/ui/access.hpp"

namespace openmoo2::ui {
namespace {

constexpr int kColourByte = 0x26;  // player record, as the battle's pictures

// One row per line, bit 4 = the left column: triangle to the right, ring, diagonal cross.
constexpr std::array<std::array<std::uint8_t, kBattleMarkSize>, 3> kMarks{{
    {0x10, 0x1C, 0x1F, 0x1C, 0x10},
    {0x0E, 0x11, 0x11, 0x11, 0x0E},
    {0x11, 0x0A, 0x04, 0x0A, 0x11},
}};

// One pixel inside the clip.
void put_clipped(Surface& surface, render::Point at, std::uint8_t colour) {
    const render::ClipRect area = surface.clip() ? *surface.clip() : whole_surface(surface);
    if (at.x >= area.x1 && at.x <= area.x2 && at.y >= area.y1 && at.y <= area.y2) {
        surface.pixels().put(at, colour);
    }
}

}  // namespace

// The empire colour of a side; none for monsters.
std::optional<std::size_t> battle_side_colour(const sim::TacticalState& state, int side) {
    const sim::RecordTable& players = state.combat.players;
    if (side < 0 || side >= players.count() || sim::layout_of(players).special(side)) {
        return std::nullopt;
    }
    return std::size_t{sim::empire_colour(players.u8(side, kColourByte))};
}

// With `signs`: the colour's shape, in a square or beside a picture's lower left pixel.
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

// With `signs` other sides' ships on the radar are diagonal crosses.
bool radar_crossed(bool own) noexcept {
    return access_look().signs && !own;
}

std::int32_t radar_cross_size(std::int32_t size) noexcept {
    return std::max(size, 3);
}

bool radar_cross_pixel(std::int32_t size, std::int32_t x, std::int32_t y) noexcept {
    return x >= 0 && y >= 0 && x < size && y < size && (x == y || x + y == size - 1);
}

// With `calm`: white corners round the moving ship instead of the pulse.
void draw_radar_current(Surface& surface, render::Point at, std::int32_t size) {
    draw_held_mark(surface, {at.x - 1, at.y - 1, size + 2, size + 2});
}

// With `signs`: marks beside the panel's list lines.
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

// With `line_colours` and `signs`: line colours in blue or orange, lost bar parts as a thin line.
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

int hit_picture(int frame, bool under_fire) noexcept {
    constexpr int kFirst = 4;  // of the row that is repeated (Plan::shield and Plan::field in tactical_beams.cpp)
    constexpr int kRow = 3;
    return under_fire && access_look().epilepsy ? kFirst + (access_slow_step() % kRow) : frame;
}

int web_picture(int tick, int frames) noexcept {
    return frames <= 0 ? 0 : (access_look().epilepsy ? access_slow_step() : tick) % frames;
}

int web_opening(int frame, int frames) noexcept {
    return access_look().epilepsy ? std::max(frames - 1, 0) : frame;
}

// With `calm`: keep the picture, then mix the changed pixels back towards it.
CalmFlashes::CalmFlashes(const Surface& surface) {
    if (access_look().calm) {
        before_ = surface.pixels();
    }
}

namespace {

// The hue of a colour in degrees; nullopt for greys and for what is too dark to show one.
std::optional<int> hue_of(const formats::Vga6& c) {
    const int high = std::max({c.r, c.g, c.b});
    const int spread = high - std::min({c.r, c.g, c.b});
    if (high < 8 || spread * 8 < high) {
        return std::nullopt;
    }
    int hue = 0;
    if (high == c.r) {
        hue = 60 * (c.g - c.b) / spread;
    } else if (high == c.g) {
        hue = 120 + 60 * (c.b - c.r) / spread;
    } else {
        hue = 240 + 60 * (c.r - c.g) / spread;
    }
    return (hue + 360) % 360;
}

// Whether `c` may stand for a weakened `flash`: never another hue, never brighter and not much paler. A grey or white
// flash takes greys only; what is nearly black has no hue to get wrong.
bool keeps_hue(const formats::Vga6& c, const formats::Vga6& flash) {
    const int high = std::max({c.r, c.g, c.b});
    if (high > std::max({flash.r, flash.g, flash.b})) {
        return false;
    }
    if (high < 8) {
        return true;
    }
    const std::optional<int> hue = hue_of(c);
    const std::optional<int> wanted = hue_of(flash);
    if (!hue || !wanted) {
        return !hue && !wanted && c.b - c.r <= flash.b - flash.r + 2;  // no bluish grey for a warm white
    }
    // Saturation as spread over brightest channel: at least two thirds of the flash's.
    const auto spread = [](const formats::Vga6& v) { return std::max({v.r, v.g, v.b}) - std::min({v.r, v.g, v.b}); };
    if (spread(c) * std::max({flash.r, flash.g, flash.b}) * 3 < spread(flash) * high * 2) {
        return false;
    }
    constexpr int kSameHue = 13;  // a yellow takes its dim browns, not olive
    const int apart = std::abs(*hue - *wanted);
    return std::min(apart, 360 - apart) <= kSameHue;
}

// The palette entry for a weakened flash: `flash` over `under`. A palette may have no entry near the usual mix, so
// nearby shares are tried too; only entries of the flash's hue count, and with none near the mix the flash's own
// colour stays.
std::uint8_t weakened(const formats::Vga6Palette& palette, std::uint8_t now, const formats::Vga6& under) {
    constexpr int kFarthestShare = 25;
    const formats::Vga6& flash = palette[now];
    std::uint8_t best = now;
    int best_miss = std::numeric_limits<int>::max();
    for (int off = -kFarthestShare; off <= kFarthestShare; off += 5) {
        const int share = access_flash_percent() + off;
        if (share > 100) {
            break;
        }
        const auto mix = [share](int a, int b) { return (a * share + b * (100 - share) + 50) / 100; };
        const int r = mix(flash.r, under.r);
        const int g = mix(flash.g, under.g);
        const int b = mix(flash.b, under.b);
        for (std::size_t i = 0; i < 255; ++i) {  // entry 255 is never searched, as in the original
            const formats::Vga6& c = palette[i];
            const int miss = (c.r - r) * (c.r - r) + (c.g - g) * (c.g - g) + (c.b - b) * (c.b - b) + off * off / 8;
            if (miss < best_miss && keeps_hue(c, flash)) {
                best_miss = miss;
                best = static_cast<std::uint8_t>(i);
            }
        }
    }
    return best;
}

}  // namespace

void CalmFlashes::soften(Surface& surface, const formats::Vga6Palette* shown) const {
    if (!before_ || before_->size() != surface.pixels().size()) {
        return;
    }
    const formats::Vga6Palette& palette = shown != nullptr ? *shown : surface.palette();
    // The mix of two colours is searched once: a flash repeats few pairs many times.
    std::vector<std::int16_t> mixed(256 * 256, -1);
    const auto old = before_->pixels();
    const auto now = surface.pixels().pixels();
    for (std::size_t i = 0; i < now.size() && i < old.size(); ++i) {
        if (now[i] == old[i]) {
            continue;
        }
        std::int16_t& slot = mixed[static_cast<std::size_t>(now[i]) * 256 + old[i]];
        if (slot < 0) {
            slot = weakened(palette, now[i], palette[old[i]]);
        }
        now[i] = static_cast<std::uint8_t>(slot);
    }
}

}  // namespace openmoo2::ui
