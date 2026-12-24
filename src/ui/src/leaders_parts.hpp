// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Shared by the files that draw the leaders screen: its text printers (leaders_screen.cpp) and the parts the Remake
// adds on a wide canvas (leaders_wide.cpp, #469).
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

#include "openmoo2/ui/leader_gifts.hpp"
#include "openmoo2/ui/leaders_screen.hpp"

namespace openmoo2::ui::leaders_parts {

using Colours = std::array<std::uint8_t, formats::kFontColourSlots>;
inline constexpr Colours kNormal = kLeaderTextNormal;
inline constexpr Colours kHover{0x3E, 0x47, 0x45, 0x47, 0x47, 0x47, 0x47, 0x47};
inline constexpr Colours kRed{0x4B, 0x81, 0x4D, 0x81, 0x81, 0x81, 0x81, 0x81};
inline constexpr Colours kDim{0x3C, 0x41, 0x40, 0x41, 0x41, 0x41, 0x41, 0x41};
// The colour ramps of the empires' text (docs/re/star-system-popup.md): slot 0 = base, the others = base + 5.
inline constexpr std::array<std::uint8_t, 8> kEmpireTextBase{73, 98, 110, 32, 62, 148, 45, 85};

render::TextStyle make_style(std::size_t font, const Colours& colours, std::int32_t spacing, unsigned outline = 0);
render::TextStyle fitted_style(const render::FontSet& fonts, const Colours& colours, std::string_view text,
                               std::size_t font, std::int32_t spacing, std::int32_t width, std::size_t min_font,
                               unsigned outline);
void print(Surface& surface, const render::FontSet& fonts, const render::TextStyle& style, std::int32_t x,
           std::int32_t y, std::string_view text);
void print_right(Surface& surface, const render::FontSet& fonts, const render::TextStyle& style, std::int32_t x,
                 std::int32_t y, std::string_view text);
void print_centered(Surface& surface, const render::FontSet& fonts, const render::TextStyle& style, std::int32_t x,
                    std::int32_t y, std::string_view text);
void draw_sprite(Surface& surface, const std::shared_ptr<const render::Sprite>& sprite, render::Point at);
void draw_thumb(Surface& surface, const LeadersArt& art, const ScrollBar& scroll, std::int32_t dx,
                bool visible = false);
// The name and value of a skill as the panel prints them.
std::string skill_value_text(std::int32_t format, std::int32_t value);

// The lines of what a leader brings along (#704, leader_gifts.cpp), `at` = the corner of the first one.
void draw_gifts(Surface& surface, const render::FontSet& fonts, const GiftPlaces& places, render::Point at,
                const Colours& colours);

// The names on the star map, the list of posts and the card (leaders_wide.cpp).
void draw_map_labels(Surface& surface, const LeadersArt& art, const sim::LeadersView& view,
                     std::span<const LeadersMapLabel> labels);
void draw_posts(Surface& surface, const LeadersArt& art, const sim::LeadersView& view, const LeadersState& state,
                const LeadersLayout& layout, Language language);
void draw_card(Surface& surface, const LeadersArt& art, const sim::LeadersView& view, const LeadersState& state,
               const LeadersLayout& layout, Language language, bool gifts);

}  // namespace openmoo2::ui::leaders_parts
