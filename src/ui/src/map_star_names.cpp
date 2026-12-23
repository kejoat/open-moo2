// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "map_star_names.hpp"

#include <algorithm>
#include <string>

#include "openmoo2/ui/access.hpp"

namespace openmoo2::ui {
namespace {

// Outline, spacing and colour limits of the names on the map.
constexpr std::uint8_t kNameOutline = 2;
constexpr std::uint8_t kNameOutlineSlot0 = 1;  // outline of the text's colour-slot-0 pixels
constexpr unsigned kNameOutlineStyle = 4;
constexpr std::int32_t kNameSpacing = 1;
constexpr int kBrightestPlain = 16;      // a glowing plain name ends at this colour
constexpr int kEmpireShades = 8;         // a glowing name in an empire's colour at most this far above its colour
constexpr std::size_t kWhiteEmpire = 3;  // two empire colours have their own rules
constexpr std::size_t kPurpleEmpire = 5;
constexpr std::uint8_t kPromiseLine[8] = {0x80, 0x7B, 0x78, 0x2C, 0x86, 0x9F, 0x83, 0x7E};
constexpr std::int32_t kGateGap = 4;

using Colours = std::array<std::uint8_t, formats::kFontColourSlots>;

// The colours of a plain name, or of an empire's, at a step of the glow.
Colours plain_colours(int shine) {
    Colours out;
    const int text =
        shine > 0 ? std::clamp(kPlainText[1] + shine * 9 / 5, int{kPlainText[0]}, kBrightestPlain) : kPlainText[1];
    out.fill(static_cast<std::uint8_t>(text));
    out[0] = kPlainText[0];
    return out;
}

Colours empire_colours(std::size_t colour, int shine) {
    Colours out;
    const std::uint8_t* base = kEmpireText[colour & 7U];
    const int more = colour == kWhiteEmpire ? shine * 7 / 4 : shine * 3 / 2;
    out.fill(static_cast<std::uint8_t>(std::min(base[1] + more, base[1] + kEmpireShades)));
    out[0] = base[0];
    return out;
}

// The name as shown: in brackets when unexplored, small letters for outposts only.
std::string shown_name(const sim::StarSight& s) {
    std::string name = s.foreign_unexplored ? "(" + s.name + ")" : s.name;
    if (s.outposts_only) {
        std::ranges::transform(name, name.begin(),
                               [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
    }
    return name;
}

// A name in the colours of every empire that has a colony at the star: each gets columns for its colonies, in the order
// of the empires. It has no outline.
void draw_shared_name(Surface& surface, const GalaxyMapArt& art, render::TextStyle style, const sim::StarSight& s,
                      const std::string& name, render::Point at, std::int32_t width,
                      const std::optional<MapMarks::Shine>& shine) {
    std::int32_t colonies = 0;
    for (const sim::StarShare& share : s.shares) {
        colonies += share.colonies;
    }
    const render::ClipRect area = *surface.clip();
    style.outline_style = 0;
    const std::int32_t unit = (width * 10 / colonies + 9) / 10;
    const int more = shine ? shine->glow : 0;
    std::int32_t from = at.x;
    for (const sim::StarShare& share : s.shares) {
        const std::int32_t to = from + std::min(width, share.colonies * unit);
        style.colours = empire_colours(share.colour, 0);
        for (std::uint8_t& c : style.colours) {
            c = static_cast<std::uint8_t>(c + more);
        }
        render::ClipRect part = area;
        part.x1 = std::max(part.x1, from);
        part.x2 = std::min(part.x2, to - 1);
        if (part.x1 <= part.x2) {
            render::draw_text(surface.pixels(), *art.fonts, style, at, name, &part);
        }
        from = to;
    }
}

}  // namespace

// The glow step for this name; with several owners it moves on.
MapMarks::Shine MapMarks::take_name(bool several) noexcept {
    if (access_look().calm) {
        return {.name = 2, .glow = 0};
    }
    const Shine out{.name = name, .glow = glow};
    if (several) {
        glow = static_cast<std::int8_t>(glow + glow_step);
        if (glow == 0 || glow == 3) {
            glow_step = static_cast<std::int8_t>(-glow_step);
        }
    }
    name = static_cast<std::int8_t>(name + name_step);
    if (name == 3 || name == -1) {
        name_step = static_cast<std::int8_t>(-name_step);
    }
    return out;
}

// The animation frame of a fleet icon.
std::uint8_t MapMarks::take_icon(std::uint8_t picture, bool marked) noexcept {
    if (picture >= icon_frame.size()) {
        return 0;
    }
    const std::uint8_t frame = marked ? icon_frame[picture] : std::uint8_t{0};
    icon_frame[picture] = static_cast<std::uint8_t>((frame + 1U) % kIconFrames);
    return frame;
}

// One pass of the map's animations for the pointed star and the fleets.
void MapMarks::pass(const sim::GalaxyView& view, std::optional<std::size_t> trip_star) noexcept {
    for (const auto& star : {trip_star, hover_star, box_star}) {
        if (star && has_map_name(view, *star)) {
            take_name(view.stars[*star].shares.size() > 1);
        }
    }
    for (std::size_t i = view.fleets.size(); i-- > 0;) {
        if (!view.fleets[i].selected && hover_fleet != i) {
            take_icon(view.fleets[i].picture, false);
        }
    }
    for (const sim::FleetSight& f : view.fleets) {
        if (f.selected) {
            take_icon(f.picture, true);
        }
    }
    if (hover_fleet && *hover_fleet < view.fleets.size()) {
        take_icon(view.fleets[*hover_fleet].picture, true);
    }
}

// Whether a star has a name on the map.
bool has_map_name(const sim::GalaxyView& view, std::size_t star) noexcept {
    return star < view.stars.size() && view.stars[star].spectral != sim::StarClass::black_hole &&
           view.stars[star].name_tone != sim::NameTone::hidden;
}

std::size_t name_font(std::uint16_t scale) noexcept {
    // Between the original's four scales (10, 15, 20, 30: larger and wide galaxies): the font of the nearest.
    return scale <= 10 ? 3 : (scale >= 25 ? 1 : 2);
}

// A star's name below it, with the signs of its owners and of a promise.
void draw_star_name(Surface& surface, const GalaxyMapArt& art, const sim::GalaxyView& view, const MapViewport& viewport,
                    std::size_t star, const std::optional<MapMarks::Shine>& shine) {
    if (!art.fonts || !has_map_name(view, star)) {
        return;
    }
    const sim::StarSight& s = view.stars[star];
    render::TextStyle style;
    style.font = name_font(viewport.scale);
    style.outline_style = kNameOutlineStyle;
    style.outline_colour = kNameOutline;
    style.outline_slot0 = kNameOutlineSlot0;
    style.hspace = kNameSpacing;
    const int bright = shine ? shine->name : 0;
    const bool owned = s.name_tone == sim::NameTone::owner;
    style.colours = owned ? empire_colours(s.owner_colour, bright) : plain_colours(bright);
    if (s.outposts_only) {
        const int darker = owned || s.foreign_unexplored ? 1 : 2;
        for (std::size_t k = 1; k < style.colours.size(); ++k) {
            style.colours[k] = static_cast<std::uint8_t>(std::max(style.colours[k] - darker, 0));
        }
    }
    const std::string name = shown_name(s);
    const render::Point c = viewport.to_screen(s.x, s.y);
    const std::int32_t width = render::text_width(*art.fonts, style, name);
    const std::int32_t top = c.y + star_sprite_width(viewport.sprite_step(), s.size) / 2 - s.size;
    std::int32_t left = c.x + 1 - width / 2;
    if (s.shares.size() > 1) {
        draw_shared_name(surface, art, style, s, name, {left, top}, width, shine);
        std::int32_t x = left - kSignBox / 2 - 1;
        for (auto it = s.shares.rbegin(); it != s.shares.rend(); ++it, x -= kSignBox) {
            draw_empire_sign(surface, {x, top + art.fonts->faces[style.font].height / 2}, it->colour);
        }
        return;
    }
    // In the whole galaxy view a name that would leave the window sticks to its left or right border. There the
    // original skips the spacing of zero-width glyphs (issue #92; inside it does not).
    const bool whole = viewport.scale == viewport.whole_scale;
    const render::ClipRect area = MapLayout::for_canvas(surface.pixels().size()).area();
    if (whole && left < area.x1) {
        left = area.x1;
        style.zero_width_no_advance = true;
    } else if (whole && left + width > area.x2) {
        left = area.x2 + 1 - width;
        style.zero_width_no_advance = true;
    }
    render::draw_text(surface.pixels(), *art.fonts, style, {left, top}, name, &*surface.clip());
    if (owned) {
        draw_empire_sign(surface, {left - kSignBox / 2 - 1, top + art.fonts->faces[style.font].height / 2},
                         s.owner_colour);
    }
    if (s.promised_to_colour < 8) {
        draw_empire_sign(surface,
                         {c.x - width / 2 + width + kSignBox / 2 + 1, top + art.fonts->faces[style.font].height},
                         s.promised_to_colour);
        // Where the name would stand without the border.
        const std::uint8_t colour = kPromiseLine[s.promised_to_colour];
        const bool lighter_above = s.promised_to_colour == kWhiteEmpire || s.promised_to_colour == kPurpleEmpire;
        const std::uint8_t second = static_cast<std::uint8_t>(lighter_above ? colour - 3 : colour + 1);
        const render::Point from{c.x - width / 2, top + art.fonts->faces[style.font].height};
        const auto line = [&](std::int32_t y, std::uint8_t index) {
            render::LinePattern pattern;
            pattern.fill(index);
            render::draw_pattern_line(surface.pixels(), {from.x, y}, {from.x + width, y}, pattern, 0, &*surface.clip());
        };
        line(from.y, colour);
        if (viewport.scale < 30) {
            line(from.y + 1, second);
        }
    }
}

// The warning of the hyperspace flux at the top of the map.
void draw_flux_label(Surface& surface, const GalaxyMapArt& art, const sim::GalaxyView& view, std::uint8_t pulse) {
    if (!view.hyperspace_flux || !art.fonts || art.flux_text.empty()) {
        return;
    }
    constexpr std::uint8_t kDark = 73;
    constexpr std::uint8_t kRed = 76;
    constexpr std::int32_t kTextTop = 24;
    const std::int32_t right = MapLayout::for_canvas(surface.pixels().size()).area().x2 - 1;
    const auto glow = static_cast<std::uint8_t>(pulse * 5 / 9);
    render::TextStyle style;
    style.font = 3;
    style.colours.fill(static_cast<std::uint8_t>(kRed + glow));
    style.colours[0] = kDark;
    style.colours[2] = static_cast<std::uint8_t>(kDark + 1 + glow);
    const std::int32_t width = render::text_width(*art.fonts, style, art.flux_text);
    const auto line = [&](std::int32_t y, std::uint8_t colour) {
        render::LinePattern pattern;
        pattern.fill(colour);
        render::draw_pattern_line(surface.pixels(), {right - width, y}, {right, y}, pattern, 0, nullptr);
    };
    line(kTextTop - 3, kDark);
    line(kTextTop - 2, kRed);
    render::draw_text(surface.pixels(), *art.fonts, style, {right + 1 - width, kTextTop}, art.flux_text, nullptr);
    const std::int32_t below = kTextTop + art.fonts->faces[style.font].height + 1;
    line(below, kRed);
    line(below + 1, kDark);
}

// The marks of jump gates at their stars.
void draw_gate_marks(Surface& surface, const GalaxyMapArt& art, const sim::GalaxyView& view,
                     const MapViewport& viewport) {
    const std::size_t small = viewport.sprite_step() != 0 ? 1 : 0;
    for (const sim::StarSight& s : view.stars) {
        const render::Sprite* left = s.gate_second ? art.gate_marks[0][small].get() : nullptr;
        const render::Sprite* right = s.gate_first ? art.gate_marks[1][small].get() : nullptr;
        if (left == nullptr && right == nullptr) {
            continue;
        }
        const render::Point c = viewport.to_screen(s.x, s.y);
        const std::int32_t height = std::max(left != nullptr ? left->size.h : 0, right != nullptr ? right->size.h : 0);
        const std::int32_t y = c.y + star_sprite_width(viewport.sprite_step(), s.size) / 2 - height;
        if (left != nullptr) {
            surface.draw(*left, {c.x - left->size.w - kGateGap, y + 2});
        }
        if (right != nullptr) {
            surface.draw(*right, {left != nullptr ? c.x + kGateGap : c.x - right->size.w - kGateGap, y});
        }
    }
}

}  // namespace openmoo2::ui
