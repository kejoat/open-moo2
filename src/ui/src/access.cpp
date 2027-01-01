// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Accessibility looks of the Remake: empire signs and line colours for colour blindness.
#include "openmoo2/ui/access.hpp"

#include <algorithm>
#include <array>

#include "openmoo2/core/log.hpp"
#include "openmoo2/render/blend.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::ui {
namespace {

// The switches in use and the language.
AccessSettings g_switches{};  // NOLINT(cppcoreguidelines-avoid-non-const-global-variables): one screen, one player
int g_flash_percent = 100;    // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
std::uint32_t g_clock = 0;    // NOLINT(cppcoreguidelines-avoid-non-const-global-variables): tick_access_clock
Language g_language = Language::english;  // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

// One row per line, bit 6 = the left column. Filled square, triangle up, diamond, ring, plus, cross, triangle down, two
// bars; for the empires 9 to 13: triangle left, triangle right, hourglass, letter H, four dots. Different in outline,
// not only in the middle.
constexpr std::array<std::array<std::uint8_t, kSignSize>, kSignCount> kSigns{{
    {0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F},
    {0x08, 0x08, 0x1C, 0x1C, 0x3E, 0x7F, 0x7F},
    {0x08, 0x1C, 0x3E, 0x7F, 0x3E, 0x1C, 0x08},
    {0x3E, 0x63, 0x41, 0x41, 0x41, 0x63, 0x3E},
    {0x1C, 0x1C, 0x7F, 0x7F, 0x7F, 0x1C, 0x1C},
    {0x63, 0x77, 0x3E, 0x1C, 0x3E, 0x77, 0x63},
    {0x7F, 0x7F, 0x3E, 0x1C, 0x1C, 0x08, 0x08},
    {0x7F, 0x7F, 0x00, 0x00, 0x00, 0x7F, 0x7F},
    {0x03, 0x0F, 0x3F, 0x7F, 0x3F, 0x0F, 0x03},
    {0x60, 0x78, 0x7E, 0x7F, 0x7E, 0x78, 0x60},
    {0x7F, 0x3E, 0x1C, 0x08, 0x1C, 0x3E, 0x7F},
    {0x63, 0x63, 0x63, 0x7F, 0x63, 0x63, 0x63},
    {0x77, 0x77, 0x77, 0x00, 0x77, 0x77, 0x77},
}};

// Blue and orange, far apart for every common kind of colour blindness (tests/ui/access_test.cpp), in 6-bit values,
// from dim to bright.
constexpr std::array<formats::Vga6, 4> kBlue{{{8, 24, 42}, {14, 32, 50}, {22, 42, 58}, {34, 52, 63}}};
constexpr std::array<formats::Vga6, 4> kOrange{{{42, 22, 0}, {52, 30, 0}, {60, 40, 4}, {63, 50, 14}}};

// The original's patterns go from dim to bright and back over eight pixels.
constexpr std::array<std::size_t, 8> kShadeOf{0, 1, 2, 3, 3, 2, 1, 0};

// The palette's nearest colour.
std::uint8_t closest(const Surface& surface, const formats::Vga6& c) noexcept {
    return render::closest_colour(surface.palette(), c.r, c.g, c.b);
}

}  // namespace

// The switches and language set at start and by the settings.
const AccessSettings& access_look() noexcept {
    return g_switches;
}

void set_access_look(const AccessSettings& switches, Language language) noexcept {
    OPENMOO2_LOG_DEBUG("ui", "access look: signs {}, line colours {}, calm {}, epilepsy {}", switches.signs,
                       switches.line_colours, switches.calm, switches.epilepsy);
    g_switches = switches;
    g_switches.calm = switches.calm || switches.epilepsy;
    g_flash_percent = switches.calm ? kCalmFlashPercent : switches.epilepsy ? kEpilepsyFlashPercent : 100;
    g_language = language;
}

void set_access_language(Language language) noexcept {
    g_language = language;
}

int access_flash_percent() noexcept {
    return g_flash_percent;
}

std::uint32_t access_clock() noexcept {
    return g_clock;
}

void tick_access_clock() noexcept {
    ++g_clock;
}

void set_access_clock(std::uint32_t ticks) noexcept {
    g_clock = ticks;
}

Language access_language() noexcept {
    return g_language;
}

// True when a pixel of the colour's sign is set.
bool sign_pixel(std::size_t colour, std::int32_t x, std::int32_t y) noexcept {
    if (colour >= kSignCount || x < 0 || y < 0 || x >= kSignSize || y >= kSignSize) {
        return false;
    }
    return ((kSigns[colour][static_cast<std::size_t>(y)] >> (kSignSize - 1 - x)) & 1) != 0;
}

bool access_signs() noexcept {
    return g_switches.signs;
}

// The sign of an empire colour, white (or in `ink`) with a black rim.
void draw_empire_sign(Surface& surface, render::Point centre, std::size_t colour, std::optional<std::uint8_t> ink) {
    if (!g_switches.signs || colour >= kSignColours) {
        return;
    }
    const std::uint8_t black = closest(surface, {0, 0, 0});
    const std::uint8_t white = ink ? *ink : closest(surface, {63, 63, 63});
    const render::ClipRect area = surface.clip() ? *surface.clip() : whole_surface(surface);
    const render::Point corner{centre.x - kSignSize / 2, centre.y - kSignSize / 2};
    for (std::int32_t y = -1; y <= kSignSize; ++y) {
        for (std::int32_t x = -1; x <= kSignSize; ++x) {
            const render::Point at{corner.x + x, corner.y + y};
            if (at.x < area.x1 || at.x > area.x2 || at.y < area.y1 || at.y > area.y2) {
                continue;
            }
            if (sign_pixel(colour, x, y)) {
                surface.pixels().put(at, white);
                continue;
            }
            bool rim = false;
            for (std::int32_t dy = -1; dy <= 1 && !rim; ++dy) {
                for (std::int32_t dx = -1; dx <= 1 && !rim; ++dx) {
                    rim = sign_pixel(colour, x + dx, y + dy);
                }
            }
            if (rim) {
                surface.pixels().put(at, black);
            }
        }
    }
}

void draw_picture_sign(Surface& surface, render::Point centre, std::size_t picture) {
    if (const auto colour = sim::picture_colour(static_cast<int>(picture))) {
        draw_empire_sign(surface, centre, *colour);
    }
}

// The owner's sign over a star of a small map.
void draw_star_sign(Surface& surface, render::Point star, std::size_t marker) {
    const render::ClipRect area = surface.clip() ? *surface.clip() : whole_surface(surface);
    const auto colour = sim::picture_colour(static_cast<int>(marker));
    if (!g_switches.signs || !colour || star.x < area.x1 || star.x > area.x2 || star.y < area.y1 || star.y > area.y2) {
        return;
    }
    draw_empire_sign(surface, star, *colour, surface.pixels().at(star));
}

// Four white corners where the calm look holds a blink.
void draw_held_mark(Surface& surface, const render::Rect& box) {
    if (!g_switches.calm) {
        return;
    }
    const std::uint8_t white = closest(surface, {63, 63, 63});
    const render::ClipRect area = surface.clip() ? *surface.clip() : whole_surface(surface);
    const auto put = [&](std::int32_t x, std::int32_t y) {
        if (x >= area.x1 && x <= area.x2 && y >= area.y1 && y <= area.y2) {
            surface.pixels().put({x, y}, white);
        }
    };
    for (const bool right : {false, true}) {
        for (const bool low : {false, true}) {
            const std::int32_t x = right ? box.x + box.w : box.x - 1;
            const std::int32_t y = low ? box.y + box.h : box.y - 1;
            put(x, y);
            put(x + (right ? -1 : 1), y);
            put(x, y + (low ? -1 : 1));
        }
    }
}

// The text style of what the signs add.
render::TextStyle access_label(const Surface& surface, std::size_t font) {
    render::TextStyle style;
    style.font = font;
    style.colours.fill(closest(surface, {63, 63, 63}));
    style.outline_style = 4;
    style.outline_colour = closest(surface, {0, 0, 0});
    return style;
}

// A line pattern in blue or orange, with a gap for bad.
render::LinePattern access_line(const Surface& surface, bool good, const render::LinePattern& original) noexcept {
    render::LinePattern out = original;
    if (g_switches.line_colours) {
        const auto& shades = good ? kBlue : kOrange;
        for (std::size_t i = 0; i < out.size(); ++i) {
            out[i] = closest(surface, shades[kShadeOf[i]]);
        }
    }
    if (g_switches.signs && !good) {
        const std::uint8_t gap = closest(surface, {0, 0, 0});
        out[0] = out[1] = out[2] = gap;
    }
    return out;
}

// A shade of blue or orange instead of the original colour.
std::uint8_t access_shade(const Surface& surface, bool good, std::size_t step, std::uint8_t original) noexcept {
    if (!g_switches.line_colours) {
        return original;
    }
    const auto& shades = good ? kBlue : kOrange;
    return closest(surface, shades[std::min(step, shades.size() - 1)]);
}

std::uint8_t access_mark(const Surface& surface, bool good, std::uint8_t original) noexcept {
    return access_shade(surface, good, 2, original);
}

}  // namespace openmoo2::ui
