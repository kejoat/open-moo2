// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/turn_line.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <string>

#include "openmoo2/formats/palette.hpp"
#include "openmoo2/ui/galaxy_map.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::size_t kFont = 2;  // that of the stardate beside the map
constexpr unsigned kRim = 4;      // a dark line around the letters, as at the names of the stars
constexpr std::int32_t kRimDots = 1;
constexpr std::int32_t kGap = 6;         // rows between the line and the edge of the map or of the picture
constexpr std::int32_t kButtonRow = 58;  // the lower rows of most screens
// The colours by their number in the small picture; 0 = nothing. A calm grey, darker than every name on the map.
constexpr std::uint8_t kLetters = 1, kSoft = 2, kDark = 3;
constexpr std::array<formats::Rgb, 4> kColours{{{0, 0, 0}, {148, 152, 164}, {66, 70, 82}, {6, 6, 12}}};

}  // namespace

TurnLinePlace turn_line_on_map(const MapLayout& map, LineSide side) noexcept {
    const render::Rect button = map.place(side == LineSide::top ? kGameButton : kZoomInButton);
    const render::ClipRect area = map.area();
    return {{button.x + button.w / 2, side == LineSide::top ? area.y1 + kGap : area.y2 + 1 - kGap}, side};
}

TurnLinePlace turn_line_on(render::Size picture, LineSide side) noexcept {
    return {{picture.w / 2, side == LineSide::top ? kGap : picture.h - kButtonRow}, side};
}

render::Rect lay_turn_line(render::Rgba32Image& picture, const render::FontSet& fonts, std::string_view utf8,
                           const TurnLinePlace& place, std::int32_t factor) {
    const std::string text = render::utf8_to_font_text(utf8);
    render::TextStyle style;
    style.font = kFont;
    style.colours.fill(kLetters);
    style.colours[0] = kSoft;  // slot 0 is the soft edge of the glyphs
    style.outline_style = kRim;
    style.outline_colour = kDark;
    const render::Size small{render::text_width(fonts, style, text) + 2 * kRimDots,
                             fonts.faces[kFont].height + 2 * kRimDots};
    if (picture.size.w < small.w || picture.size.h < small.h) {
        return {};
    }
    factor = std::max(1, std::min({factor, picture.size.w / small.w, picture.size.h / small.h}));
    const render::Size size{small.w * factor, small.h * factor};
    const std::int32_t top = place.side == LineSide::top ? place.at.y : place.at.y - size.h;
    const render::Rect box{std::clamp(place.at.x - size.w / 2, 0, picture.size.w - size.w),
                           std::clamp(top, 0, picture.size.h - size.h), size.w, size.h};
    render::Framebuffer8 letters(small);
    render::draw_text(letters, fonts, style, {kRimDots, kRimDots}, text, nullptr);
    for (std::int32_t y = 0; y < size.h; ++y) {
        for (std::int32_t x = 0; x < size.w; ++x) {
            const std::uint8_t number = letters.at({x / factor, y / factor});
            if (number == 0) {
                continue;
            }
            const formats::Rgb& c = kColours.at(number);
            const std::size_t at =
                static_cast<std::size_t>(box.y + y) * picture.pitch() + static_cast<std::size_t>(box.x + x) * 4;
            picture.bytes[at] = c.r;
            picture.bytes[at + 1] = c.g;
            picture.bytes[at + 2] = c.b;
            picture.bytes[at + 3] = 255;
        }
    }
    return box;
}

}  // namespace openmoo2::ui
